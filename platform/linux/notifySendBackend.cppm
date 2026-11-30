module;
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" char** environ;

export module notifySendBackend;
import notify;

import std;

// notify-send(libnotify)를 실행. 클릭과 닫힘은 알 수 없음
export class NotifySendBackend : public notify::Backend {
    int nextId = 1;
    bool available = false;

    static bool onPath(const std::string& name) {
        const char* path = std::getenv("PATH");
        if (!path)
            return false;

        std::string_view rest(path);
        while (!rest.empty()) {
            std::size_t colon = rest.find(':');
            std::string_view dir = rest.substr(0, colon);
            if (!dir.empty()) {
                std::string full = std::string(dir) + "/" + name;
                if (access(full.c_str(), X_OK) == 0)
                    return true;
            }
            if (colon == std::string_view::npos)
                break;
            rest.remove_prefix(colon + 1);
        }
        return false;
    }

   public:
    NotifySendBackend()
        : available(onPath("notify-send")) {}

    bool supported() const override { return available; }

    int show(const notify::Notice& n) override {
        std::string body = n.subtitle.empty() ? n.body
                                               : n.subtitle + "\n" + n.body;

        // "--" 뒤라서 '-'로 시작하는 제목도 옵션으로 읽히지 않음
        std::vector<std::string> args = {
            "notify-send", "--app-name=vkLuauRunner", "--", n.title, body
        };
        std::vector<char*> argv;
        for (std::string& a : args)
            argv.push_back(a.data());
        argv.push_back(nullptr);

        pid_t pid = 0;
        if (posix_spawnp(&pid, "notify-send", nullptr, nullptr, argv.data(), environ) != 0)
            throw std::runtime_error("cannot run notify-send");

        std::thread([pid] {
            int status = 0;
            waitpid(pid, &status, 0);
        }).detach();

        return nextId++;
    }

    void close(int) override {}
};
