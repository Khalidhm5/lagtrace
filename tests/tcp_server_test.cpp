#include "tcp_server.hpp"

#include <atomic>
#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "test_client.hpp"

using namespace std::chrono_literals;

namespace {

ServerOptions options(std::size_t workers) {
    ServerOptions result;
    result.workers = workers;
    return result;
}

std::unique_ptr<Session> make_echo() { return std::make_unique<EchoSession>(); }

bool eventually(const std::function<bool()>& check) {
    for (int i = 0; i < 500; ++i) {
        if (check()) return true;
        std::this_thread::sleep_for(10ms);
    }
    return false;
}

}  // namespace

TEST(TcpServerTest, RepeatsWhatTheClientSends) {
    RunningServer server(options(2), make_echo);
    TestClient client(server.port());
    ASSERT_TRUE(client.send("hello"));
    EXPECT_EQ(client.receive(5), "hello");
}

// 8 MB does not fit in the socket buffers, so sends and reads are split up.
TEST(TcpServerTest, LargeMessageArrivesCompleteAndInOrder) {
    RunningServer server(options(4), make_echo);
    std::string message(8 * 1024 * 1024, '\0');
    for (std::size_t i = 0; i < message.size(); ++i)
        message[i] = static_cast<char>((i * 31 + i / 4096) % 251);

    TestClient client(server.port());
    bool sent = false;
    std::thread sender([&] { sent = client.send(message); });
    const std::string reply = client.receive(message.size());
    sender.join();
    EXPECT_TRUE(sent);
    EXPECT_TRUE(reply == message);
}

TEST(TcpServerTest, ManyClientsAtOnceGetTheirOwnReplies) {
    RunningServer server(options(4), make_echo);
    std::atomic<int> correct{0};
    std::vector<std::thread> clients;
    for (int id = 0; id < 50; ++id)
        clients.emplace_back([&, id] {
            TestClient client(server.port());
            for (int i = 0; i < 100; ++i) {
                const std::string text = std::to_string(id) + ":" + std::to_string(i) + ";";
                if (client.send(text) && client.receive(text.size()) == text) ++correct;
            }
        });
    for (auto& client : clients) client.join();
    EXPECT_EQ(correct, 50 * 100);
}

// The reason for epoll: with one thread per client, the last one would wait forever.
TEST(TcpServerTest, QuietClientsDoNotBlockOthers) {
    RunningServer server(options(1), make_echo);
    std::vector<std::unique_ptr<TestClient>> quiet;
    for (int i = 0; i < 100; ++i) quiet.push_back(std::make_unique<TestClient>(server.port()));
    TestClient client(server.port());
    ASSERT_TRUE(client.send("anyone there?"));
    EXPECT_EQ(client.receive(13), "anyone there?");
}

TEST(TcpServerTest, SurvivesClientsThatDisconnectAbruptly) {
    RunningServer server(options(4), make_echo);
    for (int i = 0; i < 50; ++i) {
        TestClient client(server.port());
        ASSERT_TRUE(client.send(std::string(100000, 'x')));
        // Zero linger makes close() cut the connection instead of ending it politely.
        const linger cut{1, 0};
        ::setsockopt(client.fd(), SOL_SOCKET, SO_LINGER, &cut, sizeof cut);
    }
    TestClient next(server.port());
    ASSERT_TRUE(next.send("still here"));
    EXPECT_EQ(next.receive(10), "still here");
    EXPECT_TRUE(eventually([&] { return (*server).client_count() == 1; }));
}

TEST(TcpServerTest, DisconnectsIdleClientsButKeepsActiveOnes) {
    ServerOptions quick = options(2);
    quick.idle_timeout = 300ms;
    RunningServer server(quick, make_echo);
    TestClient idle(server.port());
    TestClient active(server.port());
    for (int i = 0; i < 12; ++i) {
        ASSERT_TRUE(active.send("x"));
        ASSERT_EQ(active.receive(1), "x");
        std::this_thread::sleep_for(50ms);
    }
    EXPECT_TRUE(idle.closed_by_server());
    EXPECT_TRUE(eventually([&] { return (*server).client_count() == 1; }));
}

TEST(TcpServerTest, HangsUpWhenFull) {
    ServerOptions small = options(2);
    small.max_clients = 2;
    RunningServer server(small, make_echo);
    TestClient a(server.port());
    TestClient b(server.port());
    ASSERT_TRUE(a.send("a") && b.send("b"));
    ASSERT_EQ(a.receive(1) + b.receive(1), "ab");
    TestClient c(server.port());
    EXPECT_TRUE(c.closed_by_server());
}

TEST(TcpServerTest, StopsWhileClientsAreBusy) {
    RunningServer server(options(4), make_echo);
    std::atomic<int> replies{0};
    std::vector<std::thread> clients;
    for (int i = 0; i < 20; ++i)
        clients.emplace_back([&] {
            TestClient client(server.port());
            while (client.send("ping") && client.receive(4) == "ping") ++replies;
        });
    EXPECT_TRUE(eventually([&] { return replies > 200; }));
    server.stop();  // hangs (and hits the test time limit) if shutdown is broken
    for (auto& client : clients) client.join();
}

// This client sends forever but never reads, so its replies pile up.
TEST(TcpServerTest, StopsWhileAClientRefusesToRead) {
    RunningServer server(options(1), make_echo);
    TestClient client(server.port());
    const timeval timeout{0, 300000};
    ::setsockopt(client.fd(), SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof timeout);
    EXPECT_FALSE(client.send(std::string(64 * 1024 * 1024, 'x')));

    TestClient other(server.port());  // the only worker is still free for others
    ASSERT_TRUE(other.send("hi"));
    EXPECT_EQ(other.receive(2), "hi");
    server.stop();
}

TEST(TcpServerTest, RejectsBadOptions) {
    ServerOptions bad = options(0);
    EXPECT_THROW(TcpServer(bad, make_echo), std::invalid_argument);
    bad = options(1);
    bad.bind_address = "nonsense";
    EXPECT_THROW(TcpServer(bad, make_echo), std::invalid_argument);
}
