module;
#include <lua.h>
#include <lualib.h>

export module luau:service.dialog;
import :common;
import :taskScheduler;
import :library.task;
import :object._enum;
import :object.dialog;
import :object.registry;
import :object.window;

import std;

export namespace luau::service {
    // 요청마다 독립. backend가 null이면 Show 호출이 오류
    class DialogService {
       private:
        struct Pending;
        struct Result;

        object::DialogBackend* backend;
        // 메인 스레드에서만 접근
        std::vector<std::shared_ptr<Pending>> pending;

        objRegInfo regInfo;

        template <int Op>
        static int lShow(lua_State* L);

        bool start(
            lua_State* L,
            int op,
            object::WindowObject* parent,
            int opts,
            int callback
        );
        void finish(Pending& p, const Result& r);
        void cancel(Pending& p);
        void dropState(lua_State* main);

        // 아무 스레드. 결과는 메인 스레드의 drain에서 한 번만 전달
        static void answer(const std::shared_ptr<Pending>& p, Result r);

       public:
        // backend는 이 객체보다 오래 살아야 함
        explicit DialogService(object::DialogBackend* backend);
        ~DialogService();

        DialogService(const DialogService&) = delete;
        DialogService& operator=(const DialogService&) = delete;

        // State보다 오래 살아야 함
        const objRegInfo& info() const { return regInfo; }
    };
}

using luau::object::DialogFilter;
using luau::object::FileDialogMode;
using luau::object::MessageDialogKind;
using luau::object::WindowObject;
using luau::service::DialogService;

namespace {
    enum Op { kOpenFile, kSaveFile, kFolder, kMessage };

    constexpr const char* kMethodNames[] =
        {"ShowOpenFile", "ShowSaveFile", "ShowFolder", "ShowMessage"};

    constexpr int kMaxFilters = 32;
    constexpr int kMaxButtons = 16;

    struct Options {
        std::string title;
        std::string defaultPath;
        bool allowMultiple = false;
        std::vector<DialogFilter> filters;
        std::string message;
        MessageDialogKind kind = MessageDialogKind::Info;
        std::vector<std::string> buttons{"OK"};
        // 1부터
        int defaultButton = 1;
    };

    // 확장자를 ;로 이은 것 또는 "*"
    bool validPattern(std::string_view p) {
        if (p == "*")
            return true;
        if (p.empty())
            return false;
        for (auto part : std::views::split(p, ';')) {
            if (std::ranges::empty(part))
                return false;
            for (char ch : part)
                if (!std::isalnum(static_cast<unsigned char>(ch)) &&
                    ch != '-' && ch != '_' && ch != '.')
                    return false;
        }
        return true;
    }

    std::string toString(lua_State* L, int idx) {
        std::size_t len;
        const char* s = lua_tolstring(L, idx, &len);
        return {s, len};
    }

    // 아래 read 함수들: 값은 스택 맨 위, 실패하면 오류 메시지, 스택은 그대로
    std::string readString(lua_State* L, const char* name, std::string& out) {
        if (lua_type(L, -1) != LUA_TSTRING)
            return std::format("{} must be a string", name);
        out = toString(L, -1);
        return {};
    }

    std::string describe(lua_State* L, int idx) {
        bool item = false;
        if (luaL_getmetafield(L, idx, "__type")) {
            item = lua_isstring(L, -1) &&
                   std::string_view(lua_tostring(L, -1)) == "EnumItem";
            lua_pop(L, 1);
        }
        if (!item)
            return luaL_typename(L, idx);
        std::string s(luaL_tolstring(L, idx, nullptr));
        lua_pop(L, 1);
        return s;
    }

    std::string readKind(lua_State* L, MessageDialogKind& out) {
        for (auto k :
             {MessageDialogKind::Info,
              MessageDialogKind::Warning,
              MessageDialogKind::Error}) {
            luau::pushEnum(L, k);
            bool same = lua_rawequal(L, -1, -2);
            lua_pop(L, 1);
            if (same) {
                out = k;
                return {};
            }
        }
        return std::format(
            "Kind: Enum.MessageKind expected, got {}", describe(L, -1)
        );
    }

    std::string readFilters(lua_State* L, std::vector<DialogFilter>& out) {
        if (!lua_istable(L, -1))
            return "Filters must be a table";
        int n = lua_objlen(L, -1);
        if (n > kMaxFilters)
            return std::format(
                "Filters can have at most {} entries", kMaxFilters
            );
        for (int k = 1; k <= n; ++k) {
            lua_rawgeti(L, -1, k);
            if (!lua_istable(L, -1)) {
                lua_pop(L, 1);
                return std::format("Filters[{}] must be a table", k);
            }
            DialogFilter f;
            for (auto [field, dst] :
                 {std::pair{"Name", &f.name},
                  std::pair{"Pattern", &f.pattern}}) {
                lua_getfield(L, -1, field);
                bool ok = lua_type(L, -1) == LUA_TSTRING;
                if (ok)
                    *dst = toString(L, -1);
                lua_pop(L, 1);
                if (!ok) {
                    lua_pop(L, 1);
                    return std::format(
                        "Filters[{}].{} must be a string", k, field
                    );
                }
            }
            lua_pop(L, 1);
            if (!validPattern(f.pattern))
                return std::format(
                    "Filters[{}].Pattern must be extensions joined by ';' "
                    "or \"*\"",
                    k
                );
            out.push_back(std::move(f));
        }
        return {};
    }

    std::string readButtons(lua_State* L, std::vector<std::string>& out) {
        if (!lua_istable(L, -1))
            return "Buttons must be a table";
        int n = lua_objlen(L, -1);
        if (n < 1 || n > kMaxButtons)
            return std::format(
                "Buttons must have 1 to {} entries", kMaxButtons
            );
        out.clear();
        for (int k = 1; k <= n; ++k) {
            lua_rawgeti(L, -1, k);
            bool ok = lua_type(L, -1) == LUA_TSTRING;
            if (ok)
                out.push_back(toString(L, -1));
            lua_pop(L, 1);
            if (!ok)
                return std::format("Buttons[{}] must be a string", k);
        }
        return {};
    }

    std::string readOption(
        lua_State* L,
        int op,
        std::string_view key,
        Options& o
    ) {
        if (key == "Title")
            return readString(L, "Title", o.title);
        if (op != kMessage) {
            if (key == "DefaultPath")
                return readString(L, "DefaultPath", o.defaultPath);
            if (key == "Filters")
                return readFilters(L, o.filters);
            if (key == "AllowMultiple" && op == kOpenFile) {
                if (!lua_isboolean(L, -1))
                    return "AllowMultiple must be a boolean";
                o.allowMultiple = lua_toboolean(L, -1) != 0;
                return {};
            }
        } else {
            if (key == "Message")
                return readString(L, "Message", o.message);
            if (key == "Kind")
                return readKind(L, o.kind);
            if (key == "Buttons")
                return readButtons(L, o.buttons);
            if (key == "DefaultButton") {
                double v =
                    lua_type(L, -1) == LUA_TNUMBER ? lua_tonumber(L, -1) : 0;
                if (v != std::trunc(v) || !(v >= 1 && v <= kMaxButtons))
                    return std::format(
                        "DefaultButton must be an integer from 1 to {}",
                        kMaxButtons
                    );
                o.defaultButton = static_cast<int>(v);
                return {};
            }
        }
        return std::format(
            "'{}' is not a valid option of {}", key, kMethodNames[op]
        );
    }

    std::string readOptions(lua_State* L, int idx, int op, Options& o) {
        if (idx) {
            lua_pushnil(L);
            while (lua_next(L, idx)) {
                std::string err = lua_type(L, -2) == LUA_TSTRING
                                      ? readOption(L, op, toString(L, -2), o)
                                      : "option names must be strings";
                if (!err.empty()) {
                    lua_pop(L, 2);
                    return err;
                }
                lua_pop(L, 1);
            }
        }
        int buttons = static_cast<int>(o.buttons.size());
        if (op == kMessage && o.defaultButton > buttons)
            return std::format(
                "DefaultButton {} is out of range ({} buttons)",
                o.defaultButton,
                buttons
            );
        return {};
    }
}

struct DialogService::Result {
    // nullopt면 취소
    std::optional<std::vector<std::string>> paths;
    // 0부터. 음수면 버튼 없이 닫힘
    int button = -1;
};

struct DialogService::Pending {
    DialogService* owner = nullptr;
    lua_State* main = nullptr;
    int op = kOpenFile;
    std::vector<std::string> labels;
    // 닫히면 창 훅이 null로 바꿈
    WindowObject* parent = nullptr;
    // yield면 대기 스레드, 콜백이면 null
    lua_State* thread = nullptr;
    // 대기 스레드 또는 콜백 함수
    int ref = LUA_NOREF;
    // coroutine.resume 뒤 다른 yield 재개 방지
    const void* frame = nullptr;
    luau::environmentContext* ctx = nullptr;
    // 메인 스레드에서만 접근
    bool done = false;
    std::atomic_flag answered;
};

DialogService::DialogService(object::DialogBackend* backend)
    : backend(backend) {
    constexpr SecurityType kLevel = SecurityType::eDefault;

    regInfo.name = "Dialog";
    regInfo.instance = this;
    regInfo.methods = {
        funcRegInfo{kMethodNames[kOpenFile], kLevel, lShow<kOpenFile>},
        funcRegInfo{kMethodNames[kSaveFile], kLevel, lShow<kSaveFile>},
        funcRegInfo{kMethodNames[kFolder], kLevel, lShow<kFolder>},
        funcRegInfo{kMethodNames[kMessage], kLevel, lShow<kMessage>},
    };

    addStateCloseHook(this, [this](lua_State* main) { dropState(main); });
}

DialogService::~DialogService() {
    removeStateCloseHook(this);
    for (const auto& p : pending) {
        p->done = true;
        if (p->parent)
            p->parent->removeGuiCloseHook(p.get());
    }
}

template <int Op>
int DialogService::lShow(lua_State* L) {
    auto& self =
        *static_cast<DialogService*>(checkObjectInstance(L, 1, "Dialog"));
    const char* name = kMethodNames[Op];
    if (!self.backend)
        luaL_error(L, "dialogs are not supported in this build");

    WindowObject* parent = nullptr;
    if (!lua_isnoneornil(L, 2)) {
        parent = static_cast<WindowObject*>(toObjectInstance(L, 2, "Window"));
        if (!parent)
            luaL_typeerror(L, 2, "Window");
    }

    int top = lua_gettop(L);
    if (top > 4)
        luaL_error(L, "Dialog:%s takes at most 3 arguments", name);
    int callback = top >= 3 && lua_isfunction(L, top) ? top : 0;
    int opts = callback == 3 ? 0 : 3;
    if (opts && !lua_isnoneornil(L, 3) && !lua_istable(L, 3))
        luaL_typeerror(L, 3, "table");
    if (opts && !lua_istable(L, 3))
        opts = 0;
    if (!callback && !lua_isnoneornil(L, 4))
        luaL_typeerror(L, 4, "function");
    if (!callback && !lua_isyieldable(L))
        luaL_error(
            L, "Dialog:%s: cannot yield from here; pass a callback", name
        );

    // start에서 lua_ref 뒤 markWait의 throw로 ref가 새는 것 방지
    luaL_checkstack(L, 4, name);
    if (!self.start(L, Op, parent, opts, callback))
        lua_error(L);
    return callback ? 0 : lua_yield(L, 0);
}

// 실패하면 오류 메시지를 push하고 false. lua_error는 호출자가: C++ 지역 소멸 뒤
bool DialogService::start(
    lua_State* L,
    int op,
    WindowObject* parent,
    int opts,
    int callback
) {
    Options o;
    if (std::string err = readOptions(L, opts, op, o); !err.empty()) {
        luaL_where(L, 1);
        lua_pushlstring(L, err.data(), err.size());
        lua_concat(L, 2);
        return false;
    }

    auto p = std::make_shared<Pending>();
    p->owner = this;
    p->main = lua_mainthread(L);
    p->op = op;
    p->parent = parent;
    if (callback) {
        p->ref = lua_ref(L, callback);
        p->ctx = internContext(L);
    } else {
        lua_pushthread(L);
        p->ref = lua_ref(L, -1);
        lua_pop(L, 1);
        p->thread = L;
        // ref는 결과까지 살아 있어 대기마다 고유
        markWait(L, p->ref, [weak = std::weak_ptr(p)] {
            // done이면 owner가 이미 소멸했을 수 있음
            if (auto self = weak.lock(); self && !self->done)
                self->owner->cancel(*self);
        });
        p->frame = library::task_frameFunc(L);
    }
    try {
        pending.push_back(p);

        if (parent && parent->guiClosed()) {
            p->parent = nullptr;
            answer(p, {});
            return true;
        }
        if (parent)
            parent->setGuiCloseHook(p.get(), [weak = std::weak_ptr(p)] {
                if (auto self = weak.lock()) {
                    self->parent = nullptr;
                    answer(self, {});
                }
            });

        if (op == kMessage) {
            p->labels = o.buttons;
            object::MessageDialogRequest r{
                o.title,
                o.message,
                o.kind,
                std::move(o.buttons),
                o.defaultButton - 1,
                parent
            };
            backend->showMessage(r, [p](int index) {
                answer(p, Result{std::nullopt, index});
            });
        } else {
            FileDialogMode mode = op == kSaveFile ? FileDialogMode::Save
                                  : op == kFolder ? FileDialogMode::Folder
                                                  : FileDialogMode::Open;
            object::FileDialogRequest r{
                mode,
                o.title,
                o.defaultPath,
                o.allowMultiple,
                std::move(o.filters),
                parent
            };
            backend->showFile(
                r, [p](std::optional<std::vector<std::string>> paths) {
                    answer(p, Result{std::move(paths)});
                }
            );
        }
    } catch (...) {
        cancel(*p);
        if (p->thread)
            cancelWait(p->thread);
        throw;
    }
    return true;
}

void DialogService::answer(const std::shared_ptr<Pending>& p, Result r) {
    if (p->answered.test_and_set())
        return;
    TaskScheduler::getInstance().post(
        [p, r = std::move(r)] {
            if (!p->done)
                p->owner->finish(*p, r);
        },
        p->main
    );
}

namespace {
    int pushResult(
        lua_State* th,
        int op,
        const std::vector<std::string>& labels,
        const std::optional<std::vector<std::string>>& paths,
        int button
    ) {
        if (op == kMessage) {
            if (button >= 0 && button < static_cast<int>(labels.size())) {
                lua_pushinteger(th, button + 1);
                const std::string& s = labels[button];
                lua_pushlstring(th, s.data(), s.size());
            } else {
                lua_pushinteger(th, 0);
                lua_pushliteral(th, "");
            }
            return 2;
        }
        if (!paths || paths->empty()) {
            lua_pushnil(th);
        } else if (op == kOpenFile) {
            lua_createtable(th, static_cast<int>(paths->size()), 0);
            for (std::size_t k = 0; k < paths->size(); ++k) {
                const std::string& s = (*paths)[k];
                lua_pushlstring(th, s.data(), s.size());
                lua_rawseti(th, -2, static_cast<int>(k + 1));
            }
        } else {
            lua_pushlstring(th, paths->front().data(), paths->front().size());
        }
        return 1;
    }
}

void DialogService::finish(Pending& p, const Result& r) {
    p.done = true;
    if (p.parent) {
        p.parent->removeGuiCloseHook(&p);
        p.parent = nullptr;
    }
    auto it = std::ranges::find_if(pending, [&](const auto& e) {
        return e.get() == &p;
    });
    std::shared_ptr<Pending> keep = std::move(*it);
    pending.erase(it);

    lua_State* main = p.main;
    if (lua_State* th = p.thread) {
        if (takeWait(th, p.ref) && lua_status(th) == LUA_YIELD &&
            library::task_frameFunc(th) == p.frame && lua_checkstack(th, 2))
            resumeThread(th, pushResult(th, p.op, p.labels, r.paths, r.button));
    } else if (lua_checkstack(main, 2)) {
        lua_State* th = lua_newthread(main);
        lua_setthreaddata(th, p.ctx);
        lua_getref(main, p.ref);
        lua_xmove(main, th, 1);
        resumeThread(th, pushResult(th, p.op, p.labels, r.paths, r.button));
        lua_pop(main, 1);
    }
    lua_unref(main, p.ref);
}

void DialogService::cancel(Pending& p) {
    if (p.done)
        return;
    p.done = true;
    p.answered.test_and_set();
    if (p.parent) {
        p.parent->removeGuiCloseHook(&p);
        p.parent = nullptr;
    }
    lua_State* main = p.main;
    lua_unref(main, p.ref);
    std::erase_if(pending, [&](const auto& e) { return e.get() == &p; });
}

void DialogService::dropState(lua_State* main) {
    std::erase_if(pending, [&](const std::shared_ptr<Pending>& p) {
        if (p->main != main)
            return false;
        p->done = true;
        if (p->parent)
            p->parent->removeGuiCloseHook(p.get());
        lua_unref(main, p->ref);
        return true;
    });
}
