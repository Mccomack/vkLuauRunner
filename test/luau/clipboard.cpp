#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
import std;
import luau;

using namespace std::chrono_literals;
using luau::object::ClipboardImage;
using luau::object::ClipboardObject;
using luau::object::LuauClipboard;

namespace {
    struct FakeClipboard : LuauClipboard {
        std::string clip = "initial";
        bool textPresent = true;
        std::optional<ClipboardImage> img;
        std::vector<std::string> mimes{"text/plain", "image/png"};
        int clears = 0;

        bool hasText() const override { return textPresent; }
        std::string text() const override { return clip; }
        void setText(const std::string& t) override {
            clip = t;
            textPresent = true;
        }
        void clear() override {
            clears++;
            textPresent = false;
            img.reset();
        }
        std::optional<ClipboardImage> image() const override { return img; }
        void setImage(ClipboardImage i) override { img = std::move(i); }
        std::vector<std::string> formats() const override { return mimes; }
    };

    struct Fixture {
        FakeClipboard fake;
        ClipboardObject clipboard{fake};
        std::unique_ptr<luau::State> main;

        explicit Fixture(luau::SecurityType level = luau::SecurityType::eDefault)
            : main(std::make_unique<luau::State>(level)) {
            luau::global::registerDefaultFunctions(**main);
            luau::object::addService(**main, clipboard.info());
            luau::sandbox(*main);
        }

        // 같은 줄에 붙여 줄 번호 유지
        std::string run(const std::string& src) {
            return exec("local Clipboard = engine:GetService('Clipboard') " + src);
        }

        // GetService를 거치지 않고 핸들을 전역으로 넘김: 멤버별 검사 확인용
        std::string runWithHandle(const std::string& src) {
            return exec(src, true);
        }

        std::string exec(const std::string& src, bool handOver = false) {
            luau::Environment env(*main);
            luau::sandbox(env);
            if (handOver) {
                luau::pushObject(*env, clipboard.info());
                lua_setglobal(*env, "Clipboard");
            }
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(*env, src);
            } catch (...) {
                testing::internal::GetCapturedStdout();
                throw;
            }
            return testing::internal::GetCapturedStdout();
        }

        std::string error(const std::string& src, bool handOver = false) {
            try {
                handOver ? runWithHandle(src) : run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump(std::chrono::milliseconds limit = 2000ms) {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + limit;
            while (s.hasPending() && std::chrono::steady_clock::now() < end) {
                s.drain();
                std::this_thread::sleep_for(1ms);
            }
            return testing::internal::GetCapturedStdout();
        }
    };
}

TEST(Clipboard, TextReadsAndWrites) {
    Fixture f;
    EXPECT_THAT(
        f.run("print(Clipboard:HasText(), Clipboard:GetText())"),
        testing::HasSubstr("true\tinitial")
    );

    f.run("Clipboard:SetText('copied\\0zero')");
    EXPECT_EQ(f.fake.clip, std::string("copied\0zero", 11));
}

TEST(Clipboard, ClearCallsBackend) {
    Fixture f;
    f.run("Clipboard:Clear()");
    EXPECT_EQ(f.fake.clears, 1);
    EXPECT_THAT(f.run("print(Clipboard:HasText())"), testing::HasSubstr("false"));
}

TEST(Clipboard, GetImageIsNilWithoutImage) {
    Fixture f;
    EXPECT_THAT(f.run("print(Clipboard:GetImage())"), testing::HasSubstr("nil"));
}

TEST(Clipboard, GetImageBuildsTable) {
    Fixture f;
    f.fake.img = ClipboardImage{2, 1, std::string("\x01\x02\x03\x04\xff\x00\x00\x80", 8)};

    std::string out = f.run(R"(
        local img = Clipboard:GetImage()
        print(img.Width, img.Height, #img.Pixels, string.byte(img.Pixels, 1), string.byte(img.Pixels, 8))
    )");
    EXPECT_THAT(out, testing::HasSubstr("2\t1\t8\t1\t128"));
}

TEST(Clipboard, SetImageStoresPixels) {
    Fixture f;
    f.run("Clipboard:SetImage(2, 3, string.rep('\\1\\2\\3\\4', 6))");

    ASSERT_TRUE(f.fake.img);
    EXPECT_EQ(f.fake.img->width, 2);
    EXPECT_EQ(f.fake.img->height, 3);
    EXPECT_EQ(f.fake.img->pixels.size(), 24u);
    EXPECT_EQ(f.fake.img->pixels.substr(0, 4), "\x01\x02\x03\x04");
}

TEST(Clipboard, SetImageRejectsWrongSizes) {
    Fixture f;
    EXPECT_THAT(
        f.error("Clipboard:SetImage(2, 2, string.rep('a', 15))"),
        testing::HasSubstr("width * height * 4 = 16 bytes, got 15")
    );
    EXPECT_THAT(
        f.error("Clipboard:SetImage(0, 2, '')"),
        testing::HasSubstr("width must be an integer between 1 and 16384")
    );
    EXPECT_THAT(
        f.error("Clipboard:SetImage(2, 1.5, '')"),
        testing::HasSubstr("height must be an integer")
    );
    EXPECT_THAT(
        f.error("Clipboard:SetImage(16385, 1, '')"),
        testing::HasSubstr("between 1 and 16384")
    );
    EXPECT_THAT(
        f.error("Clipboard:SetImage(16384, 16384, '')"),
        testing::HasSubstr("larger than")
    );
    EXPECT_THAT(f.error("Clipboard:SetImage(1, 1)"), testing::HasSubstr("string expected"));
    EXPECT_FALSE(f.fake.img);
}

TEST(Clipboard, ValidateAcceptsLimitExactly) {
    // 8192 * 8192 * 4 = 256MB
    EXPECT_NO_THROW(luau::object::validateClipboardImage(
        8192, 8192, luau::object::kMaxClipboardImageBytes
    ));
    EXPECT_THROW(
        luau::object::validateClipboardImage(8192, 8193, 8192u * 8193 * 4),
        std::invalid_argument
    );
}

TEST(Clipboard, GetFormatsListsMimeTypes) {
    Fixture f;
    EXPECT_THAT(
        f.run("local l = Clipboard:GetFormats() print(#l, l[1], l[2])"),
        testing::HasSubstr("2\ttext/plain\timage/png")
    );
    f.fake.mimes.clear();
    EXPECT_THAT(f.run("print(#Clipboard:GetFormats())"), testing::HasSubstr("0"));
}

TEST(Clipboard, ChangedEventHasNoArguments) {
    Fixture f;
    f.run("Clipboard.Changed:Connect(function(...) print('changed#' .. select('#', ...)) end)");
    f.clipboard.notifyChanged();
    EXPECT_THAT(Fixture::pump(), testing::HasSubstr("changed#0"));
}

TEST(Clipboard, EverythingNeedsDefaultLevel) {
    Fixture low(luau::SecurityType::eUntrusted);
    EXPECT_THAT(
        low.error("print('unreached')"),
        testing::AllOf(
            testing::HasSubstr("Cannot get service 'Clipboard'"),
            testing::HasSubstr("required level: 2")
        )
    );

    for (const char* call : {
             "Clipboard:HasText()", "Clipboard:GetText()", "Clipboard:SetText('x')",
             "Clipboard:Clear()", "Clipboard:GetImage()",
             "Clipboard:SetImage(1, 1, 'abcd')", "Clipboard:GetFormats()",
         })
        EXPECT_THAT(low.error(call, true), testing::HasSubstr("Cannot access")) << call;

    EXPECT_THAT(
        low.error("Clipboard.Changed:Connect(function() end)", true),
        testing::HasSubstr("required level")
    );
    EXPECT_EQ(low.fake.clip, "initial");
    EXPECT_EQ(low.fake.clears, 0);
    EXPECT_FALSE(low.fake.img);
}
