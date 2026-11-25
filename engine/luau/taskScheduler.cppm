module;

export module luau:taskScheduler;
import logger;

import std;

export namespace luau {
    class TaskScheduler {
       public:
        using Task = std::function<void()>;
        using Clock = std::chrono::steady_clock;

       private:
        struct Delayed {
            Clock::time_point due;
            std::uint64_t seq;
            Task fn;
        };

        // 가장 이른 작업이 맨 위, 같은 시각이면 먼저 넣은 순
        static bool later(const Delayed& a, const Delayed& b) {
            return a.due != b.due ? a.due > b.due : a.seq > b.seq;
        }

        mutable std::mutex mutex;
        std::vector<Task> queue;
        std::vector<Delayed> timers;
        std::uint64_t nextSeq = 0;

        static void run(Task& fn);

       public:
        TaskScheduler() = default;
        ~TaskScheduler() = default;

        TaskScheduler(const TaskScheduler&) = delete;
        TaskScheduler& operator=(const TaskScheduler&) = delete;

        static TaskScheduler& getInstance();

        // 다음 drain에서 실행한다. 스레드 안전
        void post(Task fn);

        // delay 뒤의 첫 drain에서 실행한다. 스레드 안전
        void postDelayed(Clock::duration delay, Task fn);

        std::size_t drain();

        bool hasPending() const;

        std::optional<Clock::time_point> nextDue() const;
    };
}

luau::TaskScheduler& luau::TaskScheduler::getInstance() {
    static TaskScheduler instance;

    return instance;
}

void luau::TaskScheduler::run(Task& fn) {
    try {
        fn();
    } catch (const std::exception& e) {
        Logger::Log(e.what(), "Error");
    } catch (...) {
        Logger::Log("task threw a non-standard exception", "Error");
    }
}

void luau::TaskScheduler::post(Task fn) {
    std::scoped_lock lock(mutex);
    queue.push_back(std::move(fn));
}

void luau::TaskScheduler::postDelayed(Clock::duration delay, Task fn) {
    std::scoped_lock lock(mutex);
    timers.push_back({Clock::now() + delay, nextSeq++, std::move(fn)});
    std::push_heap(timers.begin(), timers.end(), later);
}

std::size_t luau::TaskScheduler::drain() {
    std::vector<Task> ready;
    {
        std::scoped_lock lock(mutex);
        ready.swap(queue);
        // 시간이 된 지연 작업은 뒤에 이어 붙인다
        auto now = Clock::now();
        while (!timers.empty() && timers.front().due <= now) {
            std::pop_heap(timers.begin(), timers.end(), later);
            ready.push_back(std::move(timers.back().fn));
            timers.pop_back();
        }
    }

    // 락 밖 실행: 작업 안 post 허용
    for (Task& fn : ready)
        run(fn);

    return ready.size();
}

bool luau::TaskScheduler::hasPending() const {
    std::scoped_lock lock(mutex);
    return !queue.empty() || !timers.empty();
}

std::optional<luau::TaskScheduler::Clock::time_point>
luau::TaskScheduler::nextDue() const {
    std::scoped_lock lock(mutex);
    if (timers.empty())
        return std::nullopt;
    return timers.front().due;
}
