#include "web.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <thread>

#include "test_client.hpp"

using std::chrono::milliseconds;

namespace {

class WebTest : public ::testing::Test {
protected:
    std::string get(const std::string& path) {
        TestClient client(server_.port());
        EXPECT_TRUE(client.send("GET " + path + " HTTP/1.1\r\nHost: x\r\n\r\n"));
        return client.receive(1000000);  // everything until the server hangs up
    }
    static bool contains(const std::string& text, const std::string& part) {
        return text.find(part) != std::string::npos;
    }

    Monitor monitor_;
    RunningServer server_{ServerOptions{}, [this] { return std::make_unique<WebSession>(monitor_); }};
};

}  // namespace

TEST_F(WebTest, ServesPrometheusText) {
    monitor_.add(monitor_.join("pc"), {"pc", milliseconds(2), std::nullopt});
    const std::string reply = get("/metrics");
    EXPECT_EQ(reply.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
    EXPECT_TRUE(contains(reply, "lagtrace_router_latency_seconds{device=\"pc\"} 0.002\n"));
    EXPECT_FALSE(contains(reply, "lagtrace_internet_latency_seconds{"));
    EXPECT_TRUE(contains(reply, "lagtrace_likely_cause{device=\"pc\",cause=\"still measuring\"} 1\n"));
}

TEST_F(WebTest, ServesTheWholePage) {
    const std::string reply = get("/");
    EXPECT_TRUE(contains(reply, "Content-Type: text/html"));
    EXPECT_TRUE(contains(reply, "<!DOCTYPE html>"));
    EXPECT_TRUE(contains(reply, "</html>"));
}

TEST_F(WebTest, StatusWithoutComputers) {
    const std::string reply = get("/api/status");
    EXPECT_TRUE(contains(reply, "\"device_count\":0,\"overall\":null,\"devices\":[],\"events\":[]}"));
}

TEST_F(WebTest, StatusPutsTheBiggestProblemOnTop) {
    const auto pc = monitor_.join("pc");
    const auto laptop = monitor_.join("laptop");
    for (int i = 0; i < 7; ++i) {
        monitor_.add(pc, {"pc", milliseconds(2), milliseconds(20)});
        monitor_.add(laptop, {"laptop", milliseconds(95), std::nullopt});
    }
    const std::string reply = get("/api/status");
    EXPECT_TRUE(contains(reply, "\"overall\":{\"cause\":\"device\",\"device\":\"laptop\""));
    EXPECT_TRUE(contains(reply, "\"title\":\"Plug laptop in with a network cable\""));
    EXPECT_TRUE(contains(
        reply, "\"router\":[95,95,95,95,95,95,95],\"internet\":[null,null,null,null,null,null,null]"));
    EXPECT_TRUE(contains(reply, "\"text\":\"LAG, likely cause: this computer or its Wi-Fi\",\"bad\":true"));
}

TEST_F(WebTest, LimitsThePageWithManyComputers) {
    for (int i = 0; i < 200; ++i) monitor_.join("pc" + std::to_string(i));
    const std::string reply = get("/api/status");
    std::size_t listed = 0;
    for (std::size_t at = 0; (at = reply.find("{\"name\":", at)) != std::string::npos; ++at) ++listed;
    EXPECT_EQ(listed, Monitor::kMaxListed);
    EXPECT_TRUE(contains(reply, "\"device_count\":200"));
}

TEST_F(WebTest, RefusesEverythingElse) {
    EXPECT_EQ(get("/../etc/passwd").rfind("HTTP/1.1 404", 0), 0u);
    TestClient poster(server_.port());
    ASSERT_TRUE(poster.send("POST / HTTP/1.1\r\n\r\n"));
    EXPECT_EQ(poster.receive(12), "HTTP/1.1 404");
    TestClient endless(server_.port());
    endless.send(std::string(20000, 'x'));
    EXPECT_TRUE(endless.closed_by_server());
}

TEST_F(WebTest, AcceptsARequestInPieces) {
    TestClient client(server_.port());
    ASSERT_TRUE(client.send("GET /met"));
    std::this_thread::sleep_for(milliseconds(30));
    ASSERT_TRUE(client.send("rics HTTP/1.1\r\n\r\n"));
    EXPECT_EQ(client.receive(15), "HTTP/1.1 200 OK");
}
