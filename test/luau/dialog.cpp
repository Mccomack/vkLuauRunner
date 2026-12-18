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
        bool immediate = false;

        void showFile(const FileDialogRequest& r, FileDone done) override {
            files.push_back(r);
            fileDone.push_back(std::move(done));
            if (immediate)
                fileDone.back()(std::vector<std::string>{"/now"});
        }
        void showMessage(const MessageDialogRequest& r, MessageDone done) override {
            messages.push_back(r);
            messageDone.push_back(std::move(done));
            if (immediate)
                messageDone.back()(0);
        }
    };

    using Paths = std::vector<std::string>;

    struct Fixture {
        FakeDialogs dialogs;
        luau::service::DialogService service;
        testing_support::StubWindow stub;
        WindowObject window{stub};
        std::optional<luau::State> main;
        std::optional<luau::Environment> holder;

        explicit Fixture(bool withBackend = true)
            : service(withBackend ? &dialogs : nullptr) {
            main.emplace(luau::kDefaultCapabilities);
            luau::global::registerDefaultFunctions(**main);
            luau::library::registerDefaultLibraries(**main);
            luau::object::registerDefaultObjects(**main);
            luau::object::registerInstanceLibrary(**main);
            luau::object::addService(**main, service.info());
            luau::registerObject(**main, window.info());
            luau::sandbox(*main);
            holder.emplace(*main);
            luau::sandbox(*holder);
            run("D = engine:GetService('Dialog')");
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
    };
}

TEST(DialogService, OpenFileYieldsAndReturnsPaths) {
    Fixture f;
    std::string out = f.run(R"(
        print("before")
        local paths = D:ShowOpenFileAsync(Window, {
            Title = "Open image",
            AllowMultiple = true,
            DefaultPath = "/home",
            Filters = { { Name = "Images", Pattern = "png;jpg" }, { Name = "All", Pattern = "*" } },
        })
        print("selected", #paths, table.concat(paths, "|"))
    )");
    EXPECT_THAT(out, HasSubstr("before"));
    EXPECT_THAT(out, Not(HasSubstr("selected")));

    ASSERT_EQ(f.dialogs.files.size(), 1u);
    const FileDialogRequest& r = f.dialogs.files[0];
    EXPECT_EQ(r.mode, FileDialogMode::Open);
    EXPECT_EQ(r.title, "Open image");
    EXPECT_TRUE(r.allowMultiple);
    EXPECT_EQ(r.defaultPath, "/home");
    ASSERT_EQ(r.filters.size(), 2u);
    EXPECT_EQ(r.filters[0].name, "Images");
    EXPECT_EQ(r.filters[0].pattern, "png;jpg");
    EXPECT_EQ(r.filters[1].pattern, "*");
    EXPECT_EQ(r.parent, &f.window);

    f.dialogs.fileDone[0](Paths{"/a.png", "/b.jpg"});
    EXPECT_THAT(Fixture::pump(), HasSubstr("selected\t2\t/a.png|/b.jpg"));
}

TEST(DialogService, DefaultsWithoutOptionsOrParent) {
    Fixture f;
    f.run("local p = D:ShowOpenFileAsync(nil) print('open', typeof(p), #p, p[1])");
    ASSERT_EQ(f.dialogs.files.size(), 1u);
    const FileDialogRequest& r = f.dialogs.files[0];
    EXPECT_EQ(r.parent, nullptr);
    EXPECT_EQ(r.title, "");
    EXPECT_EQ(r.defaultPath, "");
    EXPECT_FALSE(r.allowMultiple);
    EXPECT_TRUE(r.filters.empty());
    f.dialogs.fileDone[0](Paths{"/one"});
    EXPECT_THAT(Fixture::pump(), HasSubstr("open\ttable\t1\t/one"));

    f.run("print('msg', D:ShowMessageAsync())");
    ASSERT_EQ(f.dialogs.messages.size(), 1u);
    const MessageDialogRequest& m = f.dialogs.messages[0];
    EXPECT_EQ(m.parent, nullptr);
    EXPECT_EQ(m.kind, MessageDialogKind::Info);
    EXPECT_EQ(m.buttons, (std::vector<std::string>{"OK"}));
    EXPECT_EQ(m.defaultButton, 0);
    EXPECT_EQ(m.message, "");
    f.dialogs.messageDone[0](0);
    EXPECT_THAT(Fixture::pump(), HasSubstr("msg\t1\tOK"));
}

TEST(DialogService, CanceledFileDialogsReturnNil) {
    Fixture f;
    f.run(R"(
        print("open", D:ShowOpenFileAsync(nil, { AllowMultiple = true }))
    )");
    f.run("print('save', D:ShowSaveFileAsync(nil, {}))");
    f.run("print('folder', D:ShowFolderAsync(nil))");
    ASSERT_EQ(f.dialogs.fileDone.size(), 3u);
    f.dialogs.fileDone[0](std::nullopt);
    f.dialogs.fileDone[1](std::nullopt);
    f.dialogs.fileDone[2](Paths{});
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("open\tnil"));
    EXPECT_THAT(out, HasSubstr("save\tnil"));
    EXPECT_THAT(out, HasSubstr("folder\tnil"));
}

TEST(DialogService, SaveAndFolderReturnOnePath) {
    Fixture f;
    f.run(R"(
        local p = D:ShowSaveFileAsync(Window, { Title = "Save", DefaultPath = "untitled.txt", Filters = { { Name = "Text", Pattern = "txt" } } })
        print("save", typeof(p), p)
    )");
    f.run("local p = D:ShowFolderAsync(nil, { Title = 'Pick' }) print('folder', typeof(p), p)");
    ASSERT_EQ(f.dialogs.files.size(), 2u);
    EXPECT_EQ(f.dialogs.files[0].mode, FileDialogMode::Save);
    EXPECT_EQ(f.dialogs.files[0].defaultPath, "untitled.txt");
    EXPECT_FALSE(f.dialogs.files[0].allowMultiple);
    EXPECT_EQ(f.dialogs.files[0].parent, &f.window);
    EXPECT_EQ(f.dialogs.files[1].mode, FileDialogMode::Folder);
    EXPECT_EQ(f.dialogs.files[1].title, "Pick");

    f.dialogs.fileDone[0](Paths{"/x/a.txt"});
    f.dialogs.fileDone[1](Paths{"/dir", "/ignored"});
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("save\tstring\t/x/a.txt"));
    EXPECT_THAT(out, HasSubstr("folder\tstring\t/dir\n"));
}

TEST(DialogService, MessageReturnsButtonIndexAndLabel) {
    Fixture f;
    f.run(R"(
        local i, label = D:ShowMessageAsync(Window, {
            Title = "Quit",
            Message = "Really?",
            Kind = Enum.MessageKind.Error,
            Buttons = { "Yes", "No" },
            DefaultButton = 2,
        })
        print("result", i, label)
    )");
    ASSERT_EQ(f.dialogs.messages.size(), 1u);
    const MessageDialogRequest& r = f.dialogs.messages[0];
    EXPECT_EQ(r.title, "Quit");
    EXPECT_EQ(r.message, "Really?");
    EXPECT_EQ(r.kind, MessageDialogKind::Error);
    EXPECT_EQ(r.buttons, (std::vector<std::string>{"Yes", "No"}));
    EXPECT_EQ(r.defaultButton, 1);
    EXPECT_EQ(r.parent, &f.window);

    f.dialogs.messageDone[0](1);
    EXPECT_THAT(Fixture::pump(), HasSubstr("result\t2\tNo"));
}

TEST(DialogService, MessageClosedWithoutButtonReturnsZero) {
    Fixture f;
    f.run("print('result', D:ShowMessageAsync(nil, { Kind = Enum.MessageKind.Warning }))");
    f.run("print('second', D:ShowMessageAsync(nil, { Buttons = { 'A' } }))");
    ASSERT_EQ(f.dialogs.messageDone.size(), 2u);
    EXPECT_EQ(f.dialogs.messages[0].kind, MessageDialogKind::Warning);
    f.dialogs.messageDone[0](-1);
    f.dialogs.messageDone[1](7);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("result\t0\t\n"));
    EXPECT_THAT(out, HasSubstr("second\t0\t\n"));
}

TEST(DialogService, CallbackDoesNotYield) {
    Fixture f;
    std::string out = f.run(R"(
        D:ShowOpenFileAsync(Window, { AllowMultiple = true }, function(paths)
            print("cb open", #paths, paths[2])
        end)
        D:ShowFolderAsync(nil, function(path) print("cb folder", path) end)
        D:ShowSaveFileAsync(nil, nil, function(path) print("cb save", path) end)
        D:ShowMessageAsync(nil, { Buttons = { "A", "B" } }, function(i, label)
            print("cb message", i, label, engine:GetService("Dialog") == D)
        end)
        print("after")
    )");
    EXPECT_THAT(out, HasSubstr("after"));
    EXPECT_THAT(out, Not(HasSubstr("cb ")));
    ASSERT_EQ(f.dialogs.fileDone.size(), 3u);
    ASSERT_EQ(f.dialogs.messageDone.size(), 1u);
    EXPECT_EQ(f.dialogs.files[1].mode, FileDialogMode::Folder);
    EXPECT_EQ(f.dialogs.files[2].mode, FileDialogMode::Save);

    f.dialogs.fileDone[0](Paths{"/a", "/b"});
    f.dialogs.fileDone[1](std::nullopt);
    f.dialogs.fileDone[2](Paths{"/s"});
    f.dialogs.messageDone[0](0);
    out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("cb open\t2\t/b"));
    EXPECT_THAT(out, HasSubstr("cb folder\tnil"));
    EXPECT_THAT(out, HasSubstr("cb save\t/s"));
    EXPECT_THAT(out, HasSubstr("cb message\t1\tA\ttrue"));
}

TEST(DialogService, CannotYieldWithoutCallbackIsAnError) {
    Fixture f;
    std::string out = f.run(R"(
        print(pcall(table.sort, { 2, 1 }, function(a, b)
            D:ShowFolderAsync(nil)
            return a < b
        end))
    )");
    EXPECT_THAT(out, HasSubstr("false"));
    EXPECT_THAT(out, HasSubstr("Dialog:ShowFolderAsync: cannot yield from here; pass a callback"));
    EXPECT_TRUE(f.dialogs.files.empty());

    f.run(R"(
        local shown = false
        table.sort({ 2, 1 }, function(a, b)
            if not shown then
                shown = true
                D:ShowMessageAsync(nil, nil, function(i) print("cb", i) end)
            end
            return a < b
        end)
    )");
    ASSERT_EQ(f.dialogs.messageDone.size(), 1u);
    f.dialogs.messageDone[0](0);
    EXPECT_THAT(Fixture::pump(), HasSubstr("cb\t1"));
}

TEST(DialogService, ClosedParentFinishesWithoutShowing) {
    Fixture f;
    f.window.requestClose(true);
    f.run("print('open', D:ShowOpenFileAsync(Window))");
    f.run("print('msg', D:ShowMessageAsync(Window, { Buttons = { 'A' } }))");
    f.run("D:ShowFolderAsync(Window, function(p) print('cb', p) end)");
    EXPECT_TRUE(f.dialogs.files.empty());
    EXPECT_TRUE(f.dialogs.messages.empty());
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("open\tnil"));
    EXPECT_THAT(out, HasSubstr("msg\t0\t\n"));
    EXPECT_THAT(out, HasSubstr("cb\tnil"));
}

TEST(DialogService, ParentClosingCancelsPendingAndDropsLateResult) {
    Fixture f;
    f.run("print('open', D:ShowOpenFileAsync(Window))");
    f.run("print('msg', D:ShowMessageAsync(Window))");
    f.run("D:ShowSaveFileAsync(Window, function(p) print('cb', p) end)");
    f.run("print('free', D:ShowFolderAsync(nil))");
    ASSERT_EQ(f.dialogs.fileDone.size(), 3u);

    f.window.requestClose(true);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("open\tnil"));
    EXPECT_THAT(out, HasSubstr("msg\t0\t\n"));
    EXPECT_THAT(out, HasSubstr("cb\tnil"));
    EXPECT_THAT(out, Not(HasSubstr("free")));

    f.dialogs.fileDone[0](Paths{"/late"});
    f.dialogs.messageDone[0](0);
    f.dialogs.fileDone[1](Paths{"/late"});
    f.dialogs.fileDone[2](Paths{"/dir"});
    out = Fixture::pump();
    EXPECT_THAT(out, Not(HasSubstr("/late")));
    EXPECT_THAT(out, Not(HasSubstr("open")));
    EXPECT_THAT(out, HasSubstr("free\t/dir"));
}

TEST(DialogService, ImmediateDoneIsDeliveredAfterTheCallReturns) {
    Fixture f;
    f.dialogs.immediate = true;

    std::string out = f.run("print('folder', D:ShowFolderAsync(nil))");
    EXPECT_THAT(out, Not(HasSubstr("folder")));
    EXPECT_THAT(Fixture::pump(), HasSubstr("folder\t/now"));

    out = f.run(R"(
        D:ShowMessageAsync(nil, function(i, label) print("callback", i, label) end)
        print("returned")
    )");
    EXPECT_THAT(out, HasSubstr("returned"));
    EXPECT_THAT(out, Not(HasSubstr("callback")));
    EXPECT_THAT(Fixture::pump(), HasSubstr("callback\t1\tOK"));
}

TEST(DialogService, DoneFromAnotherThreadIsDeliveredOnDrain) {
    Fixture f;
    f.run("print('folder', D:ShowFolderAsync(nil))");
    ASSERT_EQ(f.dialogs.fileDone.size(), 1u);
    std::thread([&] { f.dialogs.fileDone[0](Paths{"/dir"}); }).join();
    EXPECT_THAT(Fixture::pump(), HasSubstr("folder\t/dir"));
}

TEST(DialogService, SecondDoneIsIgnored) {
    Fixture f;
    f.run("print('open', D:ShowOpenFileAsync(nil))");
    f.dialogs.fileDone[0](std::nullopt);
    f.dialogs.fileDone[0](Paths{"/x"});
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("open\tnil"));
    EXPECT_THAT(out, Not(HasSubstr("/x")));
}

TEST(DialogService, RequestsAreIndependent) {
    Fixture f;
    f.run("print('first', D:ShowMessageAsync(nil, { Buttons = { 'A' } }))");
    f.run("print('second', D:ShowMessageAsync(nil, { Buttons = { 'B' } }))");
    ASSERT_EQ(f.dialogs.messageDone.size(), 2u);
    f.dialogs.messageDone[1](0);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, HasSubstr("second\t1\tB"));
    EXPECT_THAT(out, Not(HasSubstr("first")));
    f.dialogs.messageDone[0](0);
    EXPECT_THAT(Fixture::pump(), HasSubstr("first\t1\tA"));
}

TEST(DialogService, CanceledOrRedirectedThreadIsNotResumed) {
    Fixture f;
    std::string out = f.run(R"(
        waiting = task.spawn(function()
            print("got", D:ShowFolderAsync(nil))
        end)
        task.cancel(waiting)

        co = coroutine.create(function()
            print("early", D:ShowFolderAsync(nil))
            coroutine.yield()
            print("second")
        end)
        coroutine.resume(co)
        coroutine.resume(co, "manual")
    )");
    ASSERT_EQ(f.dialogs.fileDone.size(), 2u);
    EXPECT_THAT(out, HasSubstr("early\tmanual"));
    f.dialogs.fileDone[0](Paths{"/a"});
    f.dialogs.fileDone[1](Paths{"/b"});
    out = Fixture::pump();
    EXPECT_THAT(out, Not(HasSubstr("got")));
    EXPECT_THAT(out, Not(HasSubstr("second")));
    EXPECT_THAT(f.run("print(coroutine.status(co))"), HasSubstr("suspended"));
}

TEST(DialogService, CancelingWaitingThreadReleasesItBeforeTheBackendAnswers) {
    Fixture f;
    f.run(R"(
        weak = setmetatable({}, {__mode = "k"})
        local function start()
            local th = task.spawn(function() D:ShowFolderAsync(nil) end)
            weak[th] = true
            task.cancel(th)
        end
        start()
    )");
    lua_gc(**f.main, LUA_GCCOLLECT, 0);
    std::string out = f.run("print('alive', next(weak) ~= nil)");
    EXPECT_THAT(out, HasSubstr("alive\tfalse"));
    ASSERT_EQ(f.dialogs.fileDone.size(), 1u);
    f.dialogs.fileDone[0](Paths{"/late"});
    EXPECT_NO_THROW(Fixture::pump());
}

TEST(DialogService, InvalidArgumentsFail) {
    Fixture f;
    EXPECT_THAT(f.error("D:ShowFolderAsync(5)"), HasSubstr("Window expected"));
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil, 'x')"), HasSubstr("table expected"));
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil, {}, 1)"), HasSubstr("function expected"));
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil, {}, nil, 1)"), HasSubstr("at most 3 arguments"));
    EXPECT_THAT(f.error("D.ShowFolderAsync(nil)"), HasSubstr("invalid argument #1"));
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil, { 1 })"), HasSubstr("option names must be strings"));
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil, { Mode = 1 })"), HasSubstr("'Mode' is not a valid option of ShowFolderAsync"));
    EXPECT_THAT(f.error("D:ShowSaveFileAsync(nil, { AllowMultiple = true })"), HasSubstr("'AllowMultiple' is not a valid option of ShowSaveFileAsync"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Message = 'x' })"), HasSubstr("'Message' is not a valid option of ShowOpenFileAsync"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Filters = {} })"), HasSubstr("'Filters' is not a valid option of ShowMessageAsync"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Title = 1 })"), HasSubstr("Title must be a string"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { DefaultPath = false })"), HasSubstr("DefaultPath must be a string"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { AllowMultiple = 1 })"), HasSubstr("AllowMultiple must be a boolean"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = 5 })"), HasSubstr("Filters must be a table"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { 'png' } })"), HasSubstr("Filters[1] must be a table"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { { Name = 'x' } } })"), HasSubstr("Filters[1].Pattern must be a string"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { { Pattern = '*' } } })"), HasSubstr("Filters[1].Name must be a string"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { { Name = 'x', Pattern = '*.png' } } })"), HasSubstr("extensions joined by ';'"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { { Name = 'x', Pattern = 'png;;jpg' } } })"), HasSubstr("extensions"));
    EXPECT_THAT(f.error("D:ShowOpenFileAsync(nil, { Filters = { { Name = 'x', Pattern = '' } } })"), HasSubstr("extensions"));
    EXPECT_THAT(
        f.error("local t = {} for i = 1, 33 do t[i] = { Name = 'n', Pattern = '*' } end D:ShowOpenFileAsync(nil, { Filters = t })"),
        HasSubstr("Filters can have at most 32 entries")
    );
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Message = {} })"), HasSubstr("Message must be a string"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Kind = 'Error' })"), HasSubstr("Kind: Enum.MessageKind expected, got string"));
    EXPECT_THAT(
        f.error("D:ShowMessageAsync(nil, { Kind = Enum.WindowMode.Windowed })"),
        HasSubstr("Kind: Enum.MessageKind expected, got Enum.WindowMode.Windowed")
    );
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Buttons = 'OK' })"), HasSubstr("Buttons must be a table"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Buttons = {} })"), HasSubstr("Buttons must have 1 to 16 entries"));
    EXPECT_THAT(
        f.error("local t = {} for i = 1, 17 do t[i] = 'b' end D:ShowMessageAsync(nil, { Buttons = t })"),
        HasSubstr("Buttons must have 1 to 16 entries")
    );
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { Buttons = { 'a', 1 } })"), HasSubstr("Buttons[2] must be a string"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { DefaultButton = 0 })"), HasSubstr("DefaultButton must be an integer from 1 to 16"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { DefaultButton = 1.5 })"), HasSubstr("DefaultButton must be"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { DefaultButton = '1' })"), HasSubstr("DefaultButton must be"));
    EXPECT_THAT(f.error("D:ShowMessageAsync(nil, { DefaultButton = 2 })"), HasSubstr("DefaultButton 2 is out of range (1 buttons)"));
    EXPECT_THAT(
        f.error("D:ShowMessageAsync(nil, { Buttons = { 'a', 'b' }, DefaultButton = 3 }, function() end)"),
        HasSubstr("DefaultButton 3 is out of range (2 buttons)")
    );
    EXPECT_TRUE(f.dialogs.files.empty());
    EXPECT_TRUE(f.dialogs.messages.empty());
    EXPECT_EQ(f.error("D:ShowMessageAsync(nil, { Buttons = { 'a', 'b' }, DefaultButton = 2 }, function() end)"), "");
    EXPECT_EQ(f.dialogs.messages.size(), 1u);
}

TEST(DialogService, ErrorMessageHasLocation) {
    Fixture f;
    EXPECT_THAT(f.error("\n\nD:ShowFolderAsync(nil, { Title = 1 })"), HasSubstr(":3: Title must be a string"));
}

TEST(DialogService, OptionsAreSnapshotAtCall) {
    Fixture f;
    f.run(R"(
        local opts = { Title = "A", Filters = { { Name = "x", Pattern = "txt" } } }
        D:ShowOpenFileAsync(nil, opts, function() end)
        opts.Title = "B"
        opts.Filters[1].Pattern = "png"
    )");
    ASSERT_EQ(f.dialogs.files.size(), 1u);
    EXPECT_EQ(f.dialogs.files[0].title, "A");
    EXPECT_EQ(f.dialogs.files[0].filters[0].pattern, "txt");
}

TEST(DialogService, WithoutBackendCallsFail) {
    Fixture f(false);
    EXPECT_THAT(f.error("D:ShowFolderAsync(nil)"), HasSubstr("dialogs are not supported in this build"));
    EXPECT_THAT(
        f.error("D:ShowMessageAsync(nil, nil, function() end)"),
        HasSubstr("dialogs are not supported in this build")
    );
}

TEST(DialogService, NeedsDialogCapability) {
    Fixture f;
    luau::Environment none(*f.main, luau::Capability::eNone);
    luau::sandbox(none);
    lua_getglobal(**f.holder, "D");
    lua_xmove(**f.holder, *none, 1);
    lua_setglobal(*none, "D");

    auto run = [&](const std::string& src) -> std::string {
        try {
            return Fixture::runIn(*none, src);
        } catch (const std::exception& e) {
            return e.what();
        }
    };
    EXPECT_THAT(
        run("engine:GetService('Dialog')"),
        HasSubstr("Cannot get service 'Dialog'. permission: \"dialog\"")
    );
    EXPECT_THAT(
        run("D:ShowFolderAsync(nil)"),
        HasSubstr("Cannot access. permission: \"dialog\"")
    );
    EXPECT_THAT(
        run("D:ShowMessageAsync(nil, nil, function() end)"),
        HasSubstr("Cannot access. permission: \"dialog\"")
    );
    EXPECT_TRUE(f.dialogs.files.empty());
    EXPECT_TRUE(f.dialogs.messages.empty());
}

TEST(DialogService, StateCloseDropsPendingRequests) {
    std::vector<DialogBackend::FileDone> fileDone;
    std::vector<DialogBackend::MessageDone> messageDone;
    {
        Fixture f;
        f.run("print('open', D:ShowOpenFileAsync(Window))");
        f.run("D:ShowMessageAsync(nil, nil, function(i) print('cb', i) end)");
        fileDone = std::move(f.dialogs.fileDone);
        messageDone = std::move(f.dialogs.messageDone);
    }
    ASSERT_EQ(fileDone.size(), 1u);
    ASSERT_EQ(messageDone.size(), 1u);
    fileDone[0](Paths{"/x"});
    messageDone[0](0);
    std::string out = Fixture::pump();
    EXPECT_THAT(out, Not(HasSubstr("open")));
    EXPECT_THAT(out, Not(HasSubstr("cb")));
}

TEST(DialogService, ResultQueuedBeforeStateCloseIsDropped) {
    std::vector<DialogBackend::FileDone> fileDone;
    auto f = std::make_unique<Fixture>();
    f->run("print('open', D:ShowOpenFileAsync(nil))");
    f->dialogs.fileDone[0](Paths{"/x"});
    fileDone = std::move(f->dialogs.fileDone);

    testing::internal::CaptureStdout();
    f.reset();
    std::string out = testing::internal::GetCapturedStdout();
    EXPECT_THAT(out, Not(HasSubstr("open")));
    EXPECT_THAT(Fixture::pump(), Not(HasSubstr("open")));
}

TEST(DialogService, ServiceIsNotAnInstanceClass) {
    Fixture f;
    EXPECT_THAT(f.error("Instance.new('FileDialog')"), HasSubstr("Unable to create an Instance of type \"FileDialog\""));
    EXPECT_THAT(f.error("Instance.new('MessageDialog')"), HasSubstr("Unable to create an Instance"));
    EXPECT_THAT(f.error("print(Enum.FileDialogMode)"), HasSubstr("not a valid"));
    EXPECT_THAT(f.run("print(D, typeof(D))"), HasSubstr("Dialog\tDialog"));
}
