module;
#include <SDL3/SDL.h>

export module sdlDialogBackend;
import luau;
import logger;
import dialogTracker;

import std;

using luau::object::FileDialogMode;
using luau::object::FileDialogRequest;
using luau::object::MessageDialogKind;
using luau::object::MessageDialogRequest;
using luau::object::WindowObject;

// 부모 창이 닫힐 때 그 창의 파일 대화상자를 끝냄. OS별 구현은 platform/
export class DialogDismisser {
   public:
    virtual ~DialogDismisser() = default;

    // 메인 스레드. 돌아올 때까지 반복 호출됨. 안에서 SDL 콜백이 불릴 수 있음
    virtual void dismiss(SDL_Window* parent) = 0;

    // 지나면 대화상자가 안 돌아와도 창을 파괴. nullopt면 돌아올 때까지
    virtual std::optional<std::chrono::milliseconds> patience() const {
        return std::chrono::seconds(3);
    }
};

// 끝낼 수 없는 대화상자(portal, zenity): 창만 숨기고 돌아올 때까지 기다림
export class HideDialogDismisser : public DialogDismisser {
   public:
    void dismiss(SDL_Window* parent) override { SDL_HideWindow(parent); }
    std::optional<std::chrono::milliseconds> patience() const override {
        return std::nullopt;
    }
};

// 띄우기는 다음 drain으로 미룸: 모달 루프가 Show 호출 안에서 돌지 않게
export class SdlDialogBackend : public luau::object::DialogBackend {
   public:
    // 메인 스레드. 닫혔거나 모르는 창이면 null
    using WindowLookup = std::function<SDL_Window*(WindowObject*)>;

    explicit SdlDialogBackend(
        WindowLookup lookup,
        std::unique_ptr<DialogDismisser> dismisser = nullptr
    )
        : windowOf(std::move(lookup)),
          dismisser(
              dismisser ? std::move(dismisser)
                        : std::make_unique<HideDialogDismisser>()
          ),
          tracker(std::make_shared<DialogTracker>(
              [this](void* parent) {
                  this->dismisser->dismiss(static_cast<SDL_Window*>(parent));
              },
              this->dismisser->patience()
          )) {}

    // 메인 스레드. false면 대화상자를 닫는 중: 다음 루프에서 다시 호출
    bool release(SDL_Window* parent) {
        return tracker->release(parent, std::chrono::steady_clock::now());
    }

    ~SdlDialogBackend() override {
        luau::TaskScheduler::getInstance().cancelOwner(this);
    }

    SdlDialogBackend(const SdlDialogBackend&) = delete;
    SdlDialogBackend& operator=(const SdlDialogBackend&) = delete;

    void showFile(const FileDialogRequest& r, FileDone done) override {
        luau::TaskScheduler::getInstance().post(
            [this, r, done = std::move(done)] mutable {
                openFile(r, std::move(done));
            },
            this
        );
    }

    void showMessage(const MessageDialogRequest& r, MessageDone done) override {
        luau::TaskScheduler::getInstance().post(
            [this, r, done = std::move(done)] mutable {
                openMessage(r, std::move(done));
            },
            this
        );
    }

   private:
    WindowLookup windowOf;
    std::unique_ptr<DialogDismisser> dismisser;
    // 늦은 콜백이 이 객체보다 오래 쥘 수 있음
    std::shared_ptr<DialogTracker> tracker;

    // SDL이 콜백까지 filters 포인터를 씀
    struct FileCall {
        std::vector<std::string> names;
        std::vector<std::string> patterns;
        std::vector<SDL_DialogFileFilter> filters;
        FileDone done;
        std::shared_ptr<DialogTracker> tracker;
        DialogTracker::Ticket ticket = 0;

        FileCall() = default;
        FileCall(const FileCall&) = delete;
        FileCall& operator=(const FileCall&) = delete;
        // done 뒤에 알림: 그 전에는 창이 살아 있어야 함
        ~FileCall() {
            if (tracker)
                tracker->returned(ticket);
        }
    };

    // 다른 스레드일 수 있음. list가 null이면 오류, 비었으면 취소
    static void SDLCALL onFile(void* data, const char* const* list, int) {
        std::unique_ptr<FileCall> call(static_cast<FileCall*>(data));
        if (!list) {
            Logger::Log(
                std::string("file dialog failed: ") + SDL_GetError(), "Warn"
            );
            call->done(std::nullopt);
            return;
        }
        std::vector<std::string> paths;
        for (; *list; ++list)
            paths.emplace_back(*list);
        if (paths.empty())
            call->done(std::nullopt);
        else
            call->done(std::move(paths));
    }

    void openFile(const FileDialogRequest& r, FileDone done) {
        SDL_Window* parent = r.parent ? windowOf(r.parent) : nullptr;
        if (r.parent && !parent) {
            done(std::nullopt);
            return;
        }

        auto call = std::make_unique<FileCall>();
        for (const luau::object::DialogFilter& f : r.filters) {
            call->names.push_back(f.name);
            call->patterns.push_back(f.pattern);
        }
        for (std::size_t k = 0; k < r.filters.size(); ++k)
            call->filters.push_back(
                {call->names[k].c_str(), call->patterns[k].c_str()}
            );
        call->done = std::move(done);

        SDL_PropertiesID props = SDL_CreateProperties();
        if (!props) {
            Logger::Log(
                std::string("file dialog failed: ") + SDL_GetError(), "Warn"
            );
            call->done(std::nullopt);
            return;
        }
        if (!call->filters.empty()) {
            SDL_SetPointerProperty(
                props,
                SDL_PROP_FILE_DIALOG_FILTERS_POINTER,
                call->filters.data()
            );
            SDL_SetNumberProperty(
                props,
                SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER,
                static_cast<Sint64>(call->filters.size())
            );
        }
        if (parent)
            SDL_SetPointerProperty(
                props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, parent
            );
        if (!r.defaultPath.empty())
            SDL_SetStringProperty(
                props,
                SDL_PROP_FILE_DIALOG_LOCATION_STRING,
                r.defaultPath.c_str()
            );
        if (!r.title.empty())
            SDL_SetStringProperty(
                props, SDL_PROP_FILE_DIALOG_TITLE_STRING, r.title.c_str()
            );
        SDL_SetBooleanProperty(
            props,
            SDL_PROP_FILE_DIALOG_MANY_BOOLEAN,
            r.allowMultiple && r.mode != FileDialogMode::Save
        );

        if (parent) {
            call->tracker = tracker;
            call->ticket = tracker->opened(parent);
        }

        SDL_FileDialogType type = r.mode == FileDialogMode::Save
                                      ? SDL_FILEDIALOG_SAVEFILE
                                  : r.mode == FileDialogMode::Folder
                                      ? SDL_FILEDIALOG_OPENFOLDER
                                      : SDL_FILEDIALOG_OPENFILE;
        SDL_ShowFileDialogWithProperties(type, onFile, call.release(), props);
        SDL_DestroyProperties(props);
    }

    // SDL_ShowMessageBox는 메인 스레드 전용이고 닫힐 때까지 막힘
    void openMessage(const MessageDialogRequest& r, MessageDone done) {
        SDL_Window* parent = r.parent ? windowOf(r.parent) : nullptr;
        if (r.parent && !parent) {
            done(-1);
            return;
        }

        std::vector<SDL_MessageBoxButtonData> buttons;
        for (std::size_t k = 0; k < r.buttons.size(); ++k) {
            SDL_MessageBoxButtonData b{};
            b.buttonID = static_cast<int>(k);
            b.text = r.buttons[k].c_str();
            if (static_cast<int>(k) == r.defaultButton)
                b.flags = SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT;
            buttons.push_back(b);
        }

        SDL_MessageBoxData data{};
        data.flags = SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT;
        switch (r.kind) {
            case MessageDialogKind::Info:
                data.flags |= SDL_MESSAGEBOX_INFORMATION;
                break;
            case MessageDialogKind::Warning:
                data.flags |= SDL_MESSAGEBOX_WARNING;
                break;
            case MessageDialogKind::Error:
                data.flags |= SDL_MESSAGEBOX_ERROR;
                break;
        }
        data.window = parent;
        data.title = r.title.c_str();
        data.message = r.message.c_str();
        data.numbuttons = static_cast<int>(buttons.size());
        data.buttons = buttons.data();

        int id = -1;
        if (!SDL_ShowMessageBox(&data, &id)) {
            Logger::Log(
                std::string("message dialog failed: ") + SDL_GetError(), "Warn"
            );
            id = -1;
        }
        done(id);
    }
};
