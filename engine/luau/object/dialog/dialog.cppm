export module luau:object.dialog;
import :object.window;

import std;

export namespace luau::object {
    struct DialogFilter {
        std::string name;
        // "png;jpg" 또는 "*"
        std::string pattern;

        bool operator==(const DialogFilter&) const = default;
    };

    enum class FileDialogMode { Open, Save, Folder };

    struct FileDialogRequest {
        FileDialogMode mode = FileDialogMode::Open;
        std::string title;
        std::string defaultPath;
        bool allowMultiple = false;
        std::vector<DialogFilter> filters;
        // State가 끝날 때까지 유효. 창은 이미 닫혔을 수 있음
        WindowObject* parent = nullptr;
    };

    enum class MessageDialogKind { Info, Warning, Error };

    struct MessageDialogRequest {
        std::string title;
        std::string message;
        MessageDialogKind kind = MessageDialogKind::Info;
        std::vector<std::string> buttons;
        // 0부터
        int defaultButton = 0;
        WindowObject* parent = nullptr;
    };

    // OS 대화상자. show는 메인 스레드, done은 아무 스레드에서 한 번
    class DialogBackend {
       public:
        // nullopt면 취소
        using FileDone =
            std::function<void(std::optional<std::vector<std::string>>)>;
        // 0부터. 음수면 버튼 없이 닫힘
        using MessageDone = std::function<void(int)>;

        virtual ~DialogBackend() = default;

        virtual void showFile(
            const FileDialogRequest& request,
            FileDone done
        ) = 0;
        virtual void showMessage(
            const MessageDialogRequest& request,
            MessageDone done
        ) = 0;
    };
}
