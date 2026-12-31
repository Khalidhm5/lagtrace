#include "protocol.hpp"

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <vector>

using std::chrono::microseconds;

TEST(Protocol, WritesTheDocumentedFormat) {
    EXPECT_EQ(format_report({"gaming-pc", microseconds(2100), std::nullopt}),
              "REPORT gaming-pc 2100 timeout\n");
}

TEST(Protocol, ReadsAReport) {
    const auto report = parse_report("REPORT gaming-pc 2100 timeout");
    ASSERT_TRUE(report);
    EXPECT_EQ(report->device, "gaming-pc");
    EXPECT_EQ(report->router, microseconds(2100));
    EXPECT_EQ(report->internet, std::nullopt);
}

TEST(Protocol, RejectsBadLines) {
    const std::vector<std::string> bad = {
        "",
        " ",
        "REPORT",
        "REPORT pc 1",
        "REPORT pc 1 2 3",
        "REPORT pc 1 2 ",
        "report pc 1 2",
        "REPORT  1 2",
        "REPORT pc -1 2",
        "REPORT pc 1x 2",
        "REPORT pc 1 ",
        "REPORT pc 1.5 2",
        "REPORT pc 99999999999999 2",
        "REPORT p$c 1 2",
        "REPORT pc 1 2\r",
        "REPORT " + std::string(33, 'a') + " 1 2",
    };
    for (const auto& line : bad) EXPECT_FALSE(parse_report(line)) << '"' << line << '"';
}

TEST(LineReaderTest, JoinsLinesThatArriveOneByteAtATime) {
    LineReader reader;
    std::vector<std::string> lines;
    for (const char c : std::string("first\nsecond\n\nunfinished")) {
        ASSERT_TRUE(reader.feed(std::string_view(&c, 1)));
        while (auto line = reader.next_line()) lines.push_back(*line);
    }
    EXPECT_EQ(lines, (std::vector<std::string>{"first", "second", ""}));
}

TEST(LineReaderTest, SplitsSeveralLinesInOneRead) {
    LineReader reader;
    ASSERT_TRUE(reader.feed("a\nb\nc"));
    EXPECT_EQ(reader.next_line(), "a");
    EXPECT_EQ(reader.next_line(), "b");
    EXPECT_EQ(reader.next_line(), std::nullopt);
}

// Otherwise a client that never sends a newline could use up all memory.
TEST(LineReaderTest, RejectsTooLongLines) {
    LineReader ok;
    EXPECT_TRUE(ok.feed(std::string(LineReader::kMaxLine, 'x') + "\n"));
    LineReader unfinished;
    EXPECT_FALSE(unfinished.feed(std::string(LineReader::kMaxLine + 1, 'x')));
    LineReader second_line;
    EXPECT_FALSE(second_line.feed("fine\n" + std::string(LineReader::kMaxLine + 1, 'x') + "\n"));
}

// Not a full fuzz test, but a quick check that junk never crashes the parser.
TEST(Protocol, SurvivesRandomJunk) {
    std::mt19937 random(12345);
    const std::string alphabet = "REPORT pc 019-_timeout\n\r\t$";
    for (int i = 0; i < 100000; ++i) {
        std::string text(random() % 60, '\0');
        for (char& c : text)
            c = random() % 8 ? alphabet[random() % alphabet.size()] : static_cast<char>(random() % 256);
        if (const auto report = parse_report(text)) {
            const auto again =
                parse_report(format_report(*report).substr(0, format_report(*report).size() - 1));
            ASSERT_TRUE(again);
            EXPECT_EQ(again->router, report->router);
        }
    }
}
