#include "monitor.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "server_link.hpp"
#include "test_client.hpp"

using std::chrono::milliseconds;

namespace {

class MonitorTest : public ::testing::Test {
protected:
    std::string ask(TestClient& client, const std::string& report) {
        EXPECT_TRUE(client.send(report + "\n"));
        return client.receive_line();
    }

    Monitor monitor_;
    RunningServer server_{ServerOptions{}, [this] { return std::make_unique<MonitorSession>(monitor_); }};
};

}  // namespace

TEST_F(MonitorTest, ComparesTwoComputersOverTcp) {
    TestClient pc(server_.port());
    TestClient laptop(server_.port());
    std::string pc_says, laptop_says;
    for (int i = 0; i < 6; ++i) {
        pc_says = ask(pc, "REPORT pc 2000 20000");
        laptop_says = ask(laptop, "REPORT laptop 90000 150000");
    }
    EXPECT_EQ(pc_says, "CAUSE no lag");
    EXPECT_EQ(laptop_says, "CAUSE this computer or its Wi-Fi");

    // Now the internet gets slow for both, and the laptop's Wi-Fi recovers.
    for (int i = 0; i < 5; ++i) {
        pc_says = ask(pc, "REPORT pc 2000 timeout");
        laptop_says = ask(laptop, "REPORT laptop 2000 180000");
    }
    EXPECT_EQ(pc_says, "CAUSE the internet provider");
    EXPECT_EQ(laptop_says, "CAUSE the internet provider");
}

// The first computer to notice must not be blamed for everyone's problem.
TEST_F(MonitorTest, DoesNotBlameTheFirstComputerThatNoticesAnOutage) {
    TestClient pc(server_.port());
    TestClient laptop(server_.port());
    for (int i = 0; i < 6; ++i) {
        ask(pc, "REPORT pc 2000 20000");
        ask(laptop, "REPORT laptop 2000 20000");
    }
    std::string pc_says;
    for (int i = 0; i < 5; ++i) {
        for (TestClient* client : {&pc, &laptop}) {
            const std::string name = client == &pc ? "pc" : "laptop";
            const std::string says = ask(*client, "REPORT " + name + " 2000 timeout");
            EXPECT_NE(says, "CAUSE this computer or its Wi-Fi") << name << " in round " << i;
            if (client == &pc) pc_says = says;
        }
    }
    EXPECT_EQ(pc_says, "CAUSE the internet provider");
}

TEST_F(MonitorTest, AcceptsAReportSplitIntoPieces) {
    TestClient pc(server_.port());
    ASSERT_TRUE(pc.send("REPO"));
    std::this_thread::sleep_for(milliseconds(50));
    ASSERT_TRUE(pc.send("RT pc 2000 20000\n"));
    EXPECT_EQ(pc.receive_line(), "CAUSE still measuring");
}

TEST_F(MonitorTest, HangsUpOnInvalidInput) {
    for (const std::string& bad : {std::string("hello\n"), std::string(10000, 'x')}) {
        TestClient client(server_.port());
        ASSERT_TRUE(client.send(bad));
        EXPECT_EQ(client.receive_line().rfind("ERROR ", 0), 0u);
        EXPECT_TRUE(client.closed_by_server());
    }
}

TEST_F(MonitorTest, OneConnectionCannotReportForTwoComputers) {
    TestClient client(server_.port());
    ask(client, "REPORT pc 1 1");
    EXPECT_EQ(ask(client, "REPORT laptop 1 1"), "ERROR one connection is for one computer");
}

TEST_F(MonitorTest, NewestConnectionWithTheSameNameWins) {
    TestClient old_one(server_.port());
    ask(old_one, "REPORT pc 1 1");
    TestClient new_one(server_.port());
    ask(new_one, "REPORT pc 1 1");
    EXPECT_EQ(ask(old_one, "REPORT pc 1 1"), "ERROR another computer took this name");
    EXPECT_TRUE(old_one.closed_by_server());
    EXPECT_EQ(ask(new_one, "REPORT pc 1 1"), "CAUSE still measuring");  // not removed by the old one
    EXPECT_NE(monitor_.metrics().find("lagtrace_devices 1\n"), std::string::npos);
}

TEST_F(MonitorTest, AgentReconnectsAfterTheServerHangsUp) {
    ServerLink link("127.0.0.1", std::to_string(server_.port()));
    const Report good{"pc", milliseconds(1), milliseconds(10)};
    const Report bad{"not valid!", milliseconds(1), milliseconds(10)};
    EXPECT_EQ(link.exchange(good), "CAUSE still measuring");
    EXPECT_EQ(link.exchange(bad), "ERROR not a valid report");
    EXPECT_FALSE(link.exchange(good));  // notices the closed connection
    EXPECT_EQ(link.exchange(good), "CAUSE still measuring");
}

TEST_F(MonitorTest, CountsReportsFromManyThreads) {
    std::vector<std::thread> threads;
    for (int id = 0; id < 20; ++id)
        threads.emplace_back([this, id] {
            TestClient client(server_.port());
            for (int i = 0; i < 100; ++i) ask(client, "REPORT pc" + std::to_string(id) + " 1000 10000");
        });
    for (auto& thread : threads) thread.join();
    EXPECT_NE(monitor_.metrics().find("lagtrace_reports_total 2000\n"), std::string::npos);
}
