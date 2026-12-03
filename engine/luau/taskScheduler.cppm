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
        struct Entry {
            const void* owner;
            Task fn;
        };

        struct Delayed {
            Clock::time_point due;
            std::uint64_t seq;
            const void* owner;
            Task fn;
        };

        // 가장 이른 작업이 맨 위, 같은 시각이면 먼저 넣은 순
        static bool later(const Delayed& a, const Delayed& b) {
            return a.due != b.due ? a.due > b.due : a.seq > b.seq;
        }

        mutable std::mutex mutex;
        std::vector<Entry> queue;
        std::vector<Delayed> timers;
        std::uint64_t nextSeq = 0;

        static void run(Task& fn);


       public:
        TaskScheduler() = default;
        ~TaskScheduler() = default;

        TaskScheduler(const TaskScheduler&) = delete;
        TaskScheduler& operator=(const TaskScheduler&) = delete;

        static TaskScheduler& getInstance();

        void post(Task fn, const void* owner = nullptr);

        void postDelayed(Clock::duration delay, Task fn, const void* owner = nullptr);

        void postAt(
            Clock::time_point due,
            Task fn,
            const void* owner = nullptr
        );

        // 이미 실행 중인 drain 안의 작업은 못 막음
        std::size_t cancelOwner(const void* owner);

        std::size_t drain();

        bool hasReady() const;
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

void luau::TaskScheduler::post(Task fn, const void* owner) {
    std::scoped_lock lock(mutex);
    queue.push_back({owner, std::move(fn)});
}

void luau::TaskScheduler::postDelayed(
    Clock::duration delay,
    Task fn,
    const void* owner
) {
    postAt(Clock::now() + delay, std::move(fn), owner);
}

void luau::TaskScheduler::postAt(
    Clock::time_point due,
    Task fn,
    const void* owner
) {
    std::scoped_lock lock(mutex);
    timers.push_back({due, nextSeq++, owner, std::move(fn)});
    std::push_heap(timers.begin(), timers.end(), later);
}

std::size_t luau::TaskScheduler::cancelOwner(const void* owner) {
    if (!owner)
        return 0;

    std::scoped_lock lock(mutex);
    std::size_t before = queue.size() + timers.size();

    std::erase_if(queue, [&](const Entry& e) { return e.owner == owner; });
    std::erase_if(timers, [&](const Delayed& d) { return d.owner == owner; });
    std::make_heap(timers.begin(), timers.end(), later);

    return before - queue.size() - timers.size();
}

std::size_t luau::TaskScheduler::drain() {
    std::vector<Task> ready;
    {
        std::scoped_lock lock(mutex);
        ready.reserve(queue.size());
        for (Entry& e : queue)
            ready.push_back(std::move(e.fn));
        queue.clear();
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

bool luau::TaskScheduler::hasReady() const {
    std::scoped_lock lock(mutex);
    return !queue.empty();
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
