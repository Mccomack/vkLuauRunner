export module luau:service.dialog;
import :object._enum;
import :object.window;

import std;

export namespace luau::object {
    enum class FileDialogMode { Open, Save, Folder };

    struct DialogFilter {
        std::string name;
        // "png;jpg" 또는 "*"
        std::string pattern;

        bool operator==(const DialogFilter&) const = default;
    };

    struct FileDialogRequest {
        FileDialogMode mode = FileDialogMode::Open;
        std::string title;
        std::string defaultPath;
        bool allowMultiple = false;
        std::vector<DialogFilter> filters;
        // State가 끝날 때까지 유효. 창은 이미 닫혔을 수 있음
        WindowObject* parent = nullptr;
    };

    struct MessageDialogRequest {
        std::string title;
        std::string message;
        MessageDialogKind kind = MessageDialogKind::Info;
        std::vector<std::string> buttons;
        // 0부터
        int defaultButton = 0;
        WindowObject* parent = nullptr;
    };

    // 확장자를 ;로 이은 것 또는 "*"
    bool validDialogPattern(std::string_view p) {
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
