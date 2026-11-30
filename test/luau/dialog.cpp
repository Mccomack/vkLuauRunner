#include <gmock/gmock.h>
#include <gtest/gtest.h>
#include <lua.h>
#include <lualib.h>
import std;
import luau;
import stubWindow;

using namespace std::chrono_literals;
using luau::object::DialogBackend;
using luau::object::FileDialogMode;
using luau::object::FileDialogRequest;
using luau::object::MessageDialogKind;
using luau::object::MessageDialogRequest;
using luau::object::WindowObject;
using testing::HasSubstr;
using testing::Not;

namespace {
    struct FakeDialogs : DialogBackend {
        std::vector<FileDialogRequest> files;
        std::vector<FileDone> fileDone;
        std::vector<MessageDialogRequest> messages;
        std::vector<MessageDone> messageDone;

        void showFile(const FileDialogRequest& r, FileDone done) override {
            files.push_back(r);
            fileDone.push_back(std::move(done));
        }
        void showMessage(const MessageDialogRequest& r, MessageDone done) override {
            messages.push_back(r);
            messageDone.push_back(std::move(done));
        }
    };

    struct Fixture {
        testing_support::StubWindow stub;
        WindowObject window{stub};
        FakeDialogs dialogs;
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(bool withBackend = true) {
            main.emplace(luau::SecurityType::eDefault);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerInstanceLibrary(
                **main, withBackend ? &dialogs : nullptr
            );
            luau::registerObject(**main, window.info());
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
        }

        ~Fixture() {
            holder.reset();
            main.reset();
            luau::TaskScheduler::getInstance().drain();
        }

        static std::string runIn(lua_State* env, const std::string& src) {
            lua_State* th = lua_newthread(env);
            testing::internal::CaptureStdout();
            try {
                luau::run::runLuau(th, src);
            } catch (...) {
                lua_pop(env, 1);
                testing::internal::GetCapturedStdout();
                throw;
            }
            lua_pop(env, 1);
            return testing::internal::GetCapturedStdout();
        }

        std::string run(const std::string& src) { return runIn(**holder, src); }

        std::string error(const std::string& src) {
            try {
                run(src);
            } catch (const std::exception& e) {
                return e.what();
            }
            return "";
        }

        static std::string pump() {
            testing::internal::CaptureStdout();
            auto& s = luau::TaskScheduler::getInstance();
            auto end = std::chrono::steady_clock::now() + 2000ms;
            while (s.hasPending() && std::chrono::steady_clock::now() < end)
                s.drain();
            return testing::internal::GetCapturedStdout();
        }

        void collect() {
            lua_gc(**main, LUA_GCCOLLECT, 0);
            pump();
        }

        std::size_t count() const {
            return luau::object::instanceCountForTest(**main);
        }
    };

    constexpr const char* kFile = R"(
        fd = Instance.new("FileDialog")
        fd.Selected:Connect(function(paths)
            print("selected", #paths, table.concat(paths, "|"))
        end)
        fd.Canceled:Connect(function() print("canceled") end)
    )";

    constexpr const char* kMessage = R"(
        md = Instance.new("MessageDialog")
        md.Result:Connect(function(i, label) print("result", i, label) end)
    )";
}

TEST(FileDialog, DefaultsAndProperties) {
    Fixture f;
    std::string out = f.run(R"(
        local d = Instance.new("FileDialog")
        print(d.ClassName, d.Title == "", d.Mode, d.AllowMultiple, d.DefaultPath == "", #d.Filters)
        d.Title = "Pick"
        d.Mode = "Save"
        d.AllowMultiple = true
        d.DefaultPath = "/tmp/a.png"
        d.Filters = { { Name = "Images", Pattern = "png;jpg" }, { Name = "All", Pattern = "*" } }
        print(d.Title, d.Mode, d.AllowMultiple, d.DefaultPath, d.Filters[1].Name, d.Filters[2].Pattern)
        print(d:IsA("FileDialog"), d:IsA("Instance"), d:IsA("GuiBase2d"), #d:GetChildren())
    )");
    EXPECT_THAT(out, HasSubstr("FileDialog\ttrue\tOpen\tfalse\ttrue\t0"));
    EXPECT_THAT(out, HasSubstr("Pick\tSave\ttrue\t/tmp/a.png\tImages\t*"));
    EXPECT_THAT(out, HasSubstr("true\ttrue\tfalse\t0"));
}

TEST(FileDialog, InvalidValuesFail) {
    Fixture f;
    f.run("d = Instance.new('FileDialog')");
    EXPECT_THAT(f.error("d.Mode = 'Pick'"), HasSubstr("Mode must be"));
    EXPECT_THAT(f.error("d.AllowMultiple = 1"), HasSubstr("boolean"));
    EXPECT_THAT(f.error("d.Filters = 5"), HasSubstr("table"));
    EXPECT_THAT(f.error("d.Filters = { 'png' }"), HasSubstr("Filters[1] must be a table"));
    EXPECT_THAT(f.error("d.Filters = { { Name = 'x' } }"), HasSubstr("Filters[1].Pattern must be a string"));
    EXPECT_THAT(f.error("d.Filters = { { Name = 'x', Pattern = '*.png' } }"), HasSubstr("extensions"));
    EXPECT_THAT(f.error("d.Filters = { { Name = 'x', Pattern = 'png;;jpg' } }"), HasSubstr("extensions"));
    EXPECT_THAT(f.error("d.Message = 'x'"), HasSubstr("not a valid member of FileDialog"));
    EXPECT_THAT(f.error("print(d.Result)"), HasSubstr("not a valid member of FileDialog"));
    EXPECT_THAT(f.error("d.Selected = nil"), HasSubstr("cannot assign to event"));
    EXPECT_THAT(f.error("d.Show = nil"), HasSubstr("cannot assign to method"));
}

TEST(FileDialog, ShowSendsRequestAndSelectedFires) {
    Fixture f;
    f.run(kFile);
    f.run(R"(
        fd.Title = "Open image"
        fd.AllowMultiple = true
        fd.DefaultPath = "/home"
        fd.Filters = { { Name = "Images", Pattern = "png;jpg" } }
        fd.Parent = Window
        fd:Show()
    )");
    ASSERT_EQ(f.dialogs.files.size(), 1u);
    const FileDialogRequest& r = f.dialogs.files[0];
    EXPECT_EQ(r.mode, FileDialogMode::Open);
    EXPECT_EQ(r.title, "Open image");
    EXPECT_TRUE(r.allowMultiple);
    EXPECT_EQ(r.defaultPath, "/home");
    ASSERT_EQ(r.filters.size(), 1u);
    EXPECT_EQ(r.filters[0].pattern, "png;jpg");
    EXPECT_EQ(r.parent, &f.window);

    f.dialogs.fileDone[0](std::vector<std::string>{"/a.png", "/b.jpg"});
    EXPECT_THAT(Fixture::pump(), HasSubstr("selected\t2\t/a.png|/b.jpg"));
}

TEST(FileDialog, CanceledFiresAndParentDefaultsToNull) {
    Fixture f;
    f.run(kFile);
    f.run("fd:Show()");
    ASSERT_EQ(f.dialogs.files.size(), 1u);
    EXPECT_EQ(f.dialogs.files[0].parent, nullptr);
    f.dialogs.fileDone[0](std::nullopt);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("canceled"));
    EXPECT_THAT(out, Not(HasSubstr("selected")));
}

TEST(FileDialog, DoneFromAnotherThreadIsDeliveredOnDrain) {
    Fixture f;
    f.run(kFile);
    f.run("fd.Mode = 'Folder' fd:Show()");
    ASSERT_EQ(f.dialogs.files.size(), 1u);
    EXPECT_EQ(f.dialogs.files[0].mode, FileDialogMode::Folder);
    std::thread([&] {
        f.dialogs.fileDone[0](std::vector<std::string>{"/dir"});
    }).join();
    EXPECT_THAT(Fixture::pump(), HasSubstr("selected\t1\t/dir"));
}

TEST(FileDialog, SecondDoneIsIgnored) {
    Fixture f;
    f.run(kFile);
    f.run("fd:Show()");
    f.dialogs.fileDone[0](std::nullopt);
    f.dialogs.fileDone[0](std::vector<std::string>{"/x"});
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("canceled"));
    EXPECT_THAT(out, Not(HasSubstr("selected")));
}

TEST(FileDialog, ShowWhileShowingFailsUntilResult) {
    Fixture f;
    f.run(kFile);
    f.run("fd:Show()");
    EXPECT_THAT(f.error("fd:Show()"), HasSubstr("FileDialog 'FileDialog' is already showing"));
    EXPECT_EQ(f.dialogs.files.size(), 1u);

    f.dialogs.fileDone[0](std::nullopt);
    Fixture::pump();
    EXPECT_EQ(f.error("fd:Show()"), "");
    EXPECT_EQ(f.dialogs.files.size(), 2u);
}

TEST(FileDialog, RequestIsSnapshotAtShow) {
    Fixture f;
    f.run(kFile);
    f.run("fd.Title = 'A' fd:Show() fd.Title = 'B'");
    EXPECT_EQ(f.dialogs.files[0].title, "A");
}

TEST(MessageDialog, DefaultsAndProperties) {
    Fixture f;
    std::string out = f.run(R"(
        local d = Instance.new("MessageDialog")
        print(d.Kind, #d.Buttons, d.Buttons[1], d.DefaultButton, d.Message == "")
        d.Kind = "Warning"
        d.Message = "Save?"
        d.Buttons = { "Save", "Discard", "Cancel" }
        d.DefaultButton = 3
        print(d.Kind, d.Message, table.concat(d.Buttons, ","), d.DefaultButton)
    )");
    EXPECT_THAT(out, HasSubstr("Info\t1\tOK\t1\ttrue"));
    EXPECT_THAT(out, HasSubstr("Warning\tSave?\tSave,Discard,Cancel\t3"));
}

TEST(MessageDialog, InvalidValuesFail) {
    Fixture f;
    f.run("d = Instance.new('MessageDialog')");
    EXPECT_THAT(f.error("d.Kind = 'Fatal'"), HasSubstr("Kind must be"));
    EXPECT_THAT(f.error("d.Buttons = {}"), HasSubstr("Buttons must have 1 to 16"));
    EXPECT_THAT(f.error("d.Buttons = { 'a', 1 }"), HasSubstr("Buttons[2] must be a string"));
    EXPECT_THAT(f.error("d.DefaultButton = 0"), HasSubstr("DefaultButton must be"));
    EXPECT_THAT(f.error("d.DefaultButton = 1.5"), HasSubstr("DefaultButton must be"));
    EXPECT_THAT(f.error("d.Mode = 'Open'"), HasSubstr("not a valid member of MessageDialog"));
    EXPECT_THAT(f.error("d.DefaultButton = 2 d:Show()"), HasSubstr("DefaultButton 2 is out of range (1 buttons)"));
}

TEST(MessageDialog, ResultFiresWithIndexAndLabel) {
    Fixture f;
    f.run(kMessage);
    f.run(R"(
        md.Title = "Quit"
        md.Message = "Really?"
        md.Kind = "Error"
        md.Buttons = { "Yes", "No" }
        md.DefaultButton = 2
        md:Show()
    )");
    ASSERT_EQ(f.dialogs.messages.size(), 1u);
    const MessageDialogRequest& r = f.dialogs.messages[0];
    EXPECT_EQ(r.title, "Quit");
    EXPECT_EQ(r.message, "Really?");
    EXPECT_EQ(r.kind, MessageDialogKind::Error);
    EXPECT_EQ(r.buttons, (std::vector<std::string>{"Yes", "No"}));
    EXPECT_EQ(r.defaultButton, 1);

    f.dialogs.messageDone[0](1);
    EXPECT_THAT(Fixture::pump(), HasSubstr("result\t2\tNo"));

    f.run("md:Show()");
    ASSERT_EQ(f.dialogs.messageDone.size(), 2u);
    f.dialogs.messageDone[1](-1);
    EXPECT_THAT(Fixture::pump(), HasSubstr("result\t0\t\n"));
}

TEST(Dialog, ParentRules) {
    Fixture f;
    f.run(kFile);
    EXPECT_THAT(f.error("fd.Parent = Instance.new('Frame')"), HasSubstr("FileDialog can only be parented to a Window or nil"));
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = fd"), HasSubstr("FileDialog cannot have children"));
    EXPECT_THAT(f.error("Instance.new('MessageDialog', Instance.new('ScreenGui'))"), HasSubstr("MessageDialog can only be parented"));
    EXPECT_THAT(f.error("Instance.new('Frame').Parent = Window"), HasSubstr("only a ScreenGui or a dialog"));
    std::string out = f.run(R"(
        local m = Instance.new("MessageDialog", Window)
        fd.Parent = Window
        print(m.Parent == Window, fd.Parent == Window, fd:IsDescendantOf(Window))
        fd.Parent = nil
        print(fd.Parent)
    )");
    EXPECT_THAT(out, HasSubstr("true\ttrue\ttrue"));
    EXPECT_THAT(out, HasSubstr("nil"));
}

TEST(Dialog, LowLevelReadsButCannotCreateWriteOrShow) {
    Fixture f;
    f.run(kFile);
    f.run(kMessage);

    luau::Environment low(*f.main, luau::SecurityType::eNone);
    luau::sandbox(low);
    for (const char* name : {"fd", "md"}) {
        lua_getglobal(**f.holder, name);
        lua_xmove(**f.holder, *low, 1);
        lua_setglobal(*low, name);
    }

    auto run = [&](const std::string& src) -> std::string {
        try {
            return Fixture::runIn(*low, src);
        } catch (const std::exception& e) {
            return e.what();
        }
    };
    EXPECT_THAT(run("Instance.new('FileDialog')"), HasSubstr("Cannot access"));
    EXPECT_THAT(run("fd.Title = 'x'"), HasSubstr("Cannot write property 'Title'"));
    EXPECT_THAT(run("md.Buttons = { 'a' }"), HasSubstr("Cannot write property 'Buttons'"));
    EXPECT_THAT(run("fd:Show()"), HasSubstr("Cannot access"));
    EXPECT_THAT(run("md:Show()"), HasSubstr("Cannot access"));
    EXPECT_THAT(run("fd.Selected:Connect(function() end)"), Not(HasSubstr("Cannot")));
    EXPECT_THAT(run("print(fd.Mode, md.Buttons[1], md.Kind)"), HasSubstr("Open\tOK\tInfo"));
    EXPECT_TRUE(f.dialogs.files.empty());
    EXPECT_TRUE(f.dialogs.messages.empty());
}

TEST(Dialog, DestroyDiscardsPendingResult) {
    Fixture f;
    f.run(kFile);
    f.run("fd:Show() fd:Destroy()");
    Fixture::pump();
    f.dialogs.fileDone[0](std::vector<std::string>{"/late"});
    EXPECT_THAT(Fixture::pump(), Not(HasSubstr("selected")));
    EXPECT_THAT(f.error("fd:Show()"), HasSubstr("has been destroyed"));

    f.run("fd = nil");
    f.collect();
    EXPECT_EQ(f.count(), 0u);
}

TEST(Dialog, WindowCloseDestroysDialogAndDropsResult) {
    Fixture f;
    f.run(kMessage);
    f.run(R"(
        md.Parent = Window
        md.Destroying:Connect(function() print("md destroying") end)
        md:Show()
    )");
    f.window.requestClose(true);
    EXPECT_THAT(Fixture::pump(), HasSubstr("md destroying"));
    f.dialogs.messageDone[0](0);
    EXPECT_THAT(Fixture::pump(), Not(HasSubstr("result")));
    EXPECT_THAT(f.error("print(md.Kind)"), HasSubstr("has been destroyed"));
}

TEST(Dialog, ShowingDialogSurvivesCollection) {
    Fixture f;
    f.run(R"(
        local d = Instance.new("FileDialog")
        d.Canceled:Connect(function() print("late cancel") end)
        d:Show()
    )");
    f.collect();
    f.collect();
    EXPECT_EQ(f.count(), 1u);

    f.dialogs.fileDone[0](std::nullopt);
    EXPECT_THAT(Fixture::pump(), HasSubstr("late cancel"));
    f.collect();
    EXPECT_EQ(f.count(), 0u);
}

TEST(Dialog, CloneCopiesPropertiesButNotShowing) {
    Fixture f;
    f.run(kMessage);
    std::string out = f.run(R"(
        md.Buttons = { "A", "B" }
        md.Message = "m"
        md:Show()
        local c = md:Clone()
        print(c.ClassName, table.concat(c.Buttons, ","), c.Message)
        c:Show()
    )");
    EXPECT_THAT(out, HasSubstr("MessageDialog\tA,B\tm"));
    EXPECT_EQ(f.dialogs.messages.size(), 2u);
}

TEST(Dialog, ChangedFiresForDialogProperties) {
    Fixture f;
    f.run(kFile);
    f.run(R"(
        fd.Changed:Connect(function(p) print("changed", p) end)
        fd.Title = "x"
        fd.Title = "x"
        fd.Filters = { { Name = "a", Pattern = "txt" } }
    )");
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("changed\tTitle"));
    EXPECT_THAT(out, HasSubstr("changed\tFilters"));
    EXPECT_EQ(out.find("changed\tTitle"), out.rfind("changed\tTitle"));
}

TEST(Dialog, WithoutBackendShowFails) {
    Fixture f(false);
    f.run(kFile);
    EXPECT_THAT(f.error("fd:Show()"), HasSubstr("dialogs are not supported"));
    EXPECT_THAT(f.error("fd:Show()"), Not(HasSubstr("already showing")));
}

TEST(Dialog, DoneAfterStateCloseIsHarmless) {
    std::vector<DialogBackend::FileDone> pending;
    {
        Fixture f;
        f.run(kFile);
        f.run("fd:Show()");
        pending = std::move(f.dialogs.fileDone);
    }
    pending[0](std::vector<std::string>{"/x"});
    EXPECT_THAT(Fixture::pump(), Not(HasSubstr("selected")));
}
