module;
#include <SDL3/SDL.h>

export module sdlDialogBackend;
import luau;
import logger;

import std;

using luau::object::FileDialogMode;
using luau::object::FileDialogRequest;
using luau::object::MessageDialogKind;
using luau::object::MessageDialogRequest;
using luau::object::WindowObject;

// 띄우기는 다음 drain으로 미룸: 모달 루프가 Show 호출 안에서 돌지 않게
export class SdlDialogBackend : public luau::object::DialogBackend {
   public:
    // 메인 스레드. 닫혔거나 모르는 창이면 null
    using WindowLookup = std::function<SDL_Window*(WindowObject*)>;

    explicit SdlDialogBackend(WindowLookup lookup)
        : windowOf(std::move(lookup)) {}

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

    // SDL이 콜백까지 filters 포인터를 씀
    struct FileCall {
        std::vector<std::string> names;
        std::vector<std::string> patterns;
        std::vector<SDL_DialogFileFilter> filters;
        FileDone done;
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
