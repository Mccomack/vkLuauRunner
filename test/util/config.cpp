#include <gtest/gtest.h>

import Config;
import std;

namespace fs = std::filesystem;

namespace {
    struct TempConfig {
        fs::path path;

        explicit TempConfig(const std::string& content) {
            static std::atomic<int> counter = 0;
            path = fs::temp_directory_path() /
                   std::format(
                       "config_test_{}_{}.json",
                       std::chrono::steady_clock::now()
                           .time_since_epoch()
                           .count(),
                       counter++
                   );
            std::ofstream(path) << content;
        }

        ~TempConfig() {
            std::error_code ec;
            fs::remove(path, ec);
        }

        std::string read() const {
            std::ifstream in(path);
            std::ostringstream ss;
            ss << in.rdbuf();
            return ss.str();
        }
    };
}

TEST(Config, LoadsValidObject) {
    TempConfig file(R"({"sampleKey": 30})");

    Config c(file.path);
    EXPECT_TRUE(c.Load());
    EXPECT_EQ(c.Get<int>("sampleKey", 60), 30);
}

TEST(Config, InvalidJsonUsesDefaultsAndKeepsFile) {
    const std::string broken = "{ \"sampleKey\": ";
    TempConfig file(broken);

    {
        Config c(file.path);
        EXPECT_FALSE(c.Load());
        EXPECT_EQ(c.Get<int>("sampleKey", 60), 60);
    }

    EXPECT_EQ(file.read(), broken);
}

TEST(Config, NonObjectRootUsesDefaults) {
    TempConfig file("[1, 2, 3]");

    Config c(file.path);
    EXPECT_FALSE(c.Load());
    EXPECT_EQ(c.Get<int>("sampleKey", 60), 60);
}

TEST(Config, WrongTypeReturnsDefault) {
    TempConfig file(R"({"sampleKey": "fast"})");

    Config c(file.path);
    EXPECT_TRUE(c.Load());
    EXPECT_EQ(c.Get<int>("sampleKey", 60), 60);
}
