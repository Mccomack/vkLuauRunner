module;
#include <SDL3/SDL.h>

export module notify;
import utf8;

import std;

export namespace notify {
    struct Notice {
        std::string title;
        std::string body;
        // macOS만 따로 표시. 다른 OS는 본문 앞에 붙임
        std::string subtitle;
        bool silent = false;
    };

    enum class EventKind { Clicked = 1, Closed = 2 };

    // user.code는 알림 id, user.data1은 EventKind
    Uint32 eventType();

    // 어느 스레드에서든 호출 가능
    void postEvent(int id, EventKind kind);

    // OS별 구현(platform/). 메인 스레드에서만 호출
    class Backend {
       public:
        virtual ~Backend() = default;

        virtual bool supported() const = 0;

        // 0보다 큰 id. 실패하면 std::runtime_error. 클릭과 닫힘은 postEvent로
        virtual int show(const Notice& notice) = 0;

        // 모르는 id나 이미 닫힌 알림은 무시
        virtual void close(int id) = 0;
    };

    class NullBackend : public Backend {
       public:
        bool supported() const override { return false; }
        int show(const Notice&) override {
            throw std::runtime_error(
                "notifications are not supported on this platform"
            );
        }
        void close(int) override {}
    };

    // NUL 없음, 올바른 UTF-8
    bool validText(std::string_view text);

    struct Limits {
        std::size_t title = 256;
        std::size_t body = 4096;
        std::size_t subtitle = 256;
        // window 안에 burst개까지
        std::size_t burst = 5;
        std::chrono::steady_clock::duration window = std::chrono::seconds(1);
        // 기억하는 열린 알림 수. 넘으면 가장 오래된 것을 잊음
        std::size_t tracked = 256;
    };

    // 검증과 빈도 제한 뒤 백엔드에 넘김. 메인 스레드 전용
    class Center {
       public:
        using Clock = std::chrono::steady_clock;
        using Now = std::function<Clock::time_point()>;

        explicit Center(
            std::unique_ptr<Backend> backend,
            Limits limits = Limits(),
            Now now = &Clock::now
        );

        bool supported() const { return backend->supported(); }

        // 잘못된 값은 std::invalid_argument,
        // 미지원과 빈도 초과는 std::runtime_error
        int show(const Notice& notice);

        // 열려 있던 알림이면 true
        bool close(int id);

        // 이벤트를 스크립트에 알릴지: 열린 알림이면 true를 돌려주고 잊음
        bool resolve(int id);

       private:
        std::unique_ptr<Backend> backend;
        Limits limits;
        Now now;
        std::deque<Clock::time_point> recent;
        std::deque<int> open;

        void check(std::string_view what, const std::string& text, std::size_t max)
            const;
    };
}

Uint32 notify::eventType() {
    static const Uint32 type = SDL_RegisterEvents(1);
    return type;
}

void notify::postEvent(int id, EventKind kind) {
    SDL_Event e{};
    e.type = eventType();
    e.user.code = id;
    e.user.data1 = reinterpret_cast<void*>(static_cast<std::intptr_t>(kind));
    SDL_PushEvent(&e);
}

bool notify::validText(std::string_view text) {
    return text.find('\0') == std::string_view::npos && utf8::valid(text);
}

notify::Center::Center(
    std::unique_ptr<Backend> b,
    Limits l,
    Now n
)
    : backend(b ? std::move(b) : std::make_unique<NullBackend>()),
      limits(l),
      now(std::move(n)) {}

void notify::Center::check(
    std::string_view what,
    const std::string& text,
    std::size_t max
) const {
    if (text.size() > max)
        throw std::invalid_argument(
            std::format("notification {} is longer than {} bytes", what, max)
        );
    if (!validText(text))
        throw std::invalid_argument(std::format(
            "notification {} must be UTF-8 without NUL characters", what
        ));
}

int notify::Center::show(const Notice& notice) {
    if (notice.title.empty())
        throw std::invalid_argument("notification title must not be empty");
    check("title", notice.title, limits.title);
    check("body", notice.body, limits.body);
    check("subtitle", notice.subtitle, limits.subtitle);

    if (!backend->supported())
        throw std::runtime_error(
            "notifications are not supported on this platform"
        );

    Clock::time_point t = now();
    while (!recent.empty() && t - recent.front() >= limits.window)
        recent.pop_front();
    if (recent.size() >= limits.burst)
        throw std::runtime_error(std::format(
            "too many notifications (at most {} per {} ms)",
            limits.burst,
            std::chrono::duration_cast<std::chrono::milliseconds>(limits.window)
                .count()
        ));

    int id = backend->show(notice);
    recent.push_back(t);

    open.push_back(id);
    if (open.size() > limits.tracked)
        open.pop_front();
    return id;
}

bool notify::Center::resolve(int id) {
    auto it = std::ranges::find(open, id);
    if (it == open.end())
        return false;
    open.erase(it);
    return true;
}

bool notify::Center::close(int id) {
    if (!resolve(id))
        return false;
    backend->close(id);
    return true;
}
