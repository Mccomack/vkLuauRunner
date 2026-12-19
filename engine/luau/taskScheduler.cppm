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
        // 실행 중인 drain 묶음. cancelOwner가 남은 작업을 비움
        std::vector<std::vector<Entry>*> draining;
        std::condition_variable wakeup;
        bool woken = false;
        std::shared_ptr<const std::function<void()>> waker;

        static void run(Task& fn);
        void notify();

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

        // 실행 중인 drain에서 아직 안 돈 작업도 지움
        std::size_t cancelOwner(const void* owner);

        // 예약 작업 전부를 by만큼 미룸: 일시정지한 시간 빼기
        void shiftTimers(Clock::duration by);

        std::size_t drain();

        bool hasReady() const;
        std::size_t readyCount() const;
        bool hasPending() const;

        std::optional<Clock::time_point> nextDue() const;

        // 아무 스레드에서 호출. waitUntil 중이 아니어도 다음 한 번을 깨움
        void wake();
        // 준비된 작업, 만기 타이머, wake가 있으면 true. deadline이면 false
        bool waitUntil(Clock::time_point deadline);

        // post, postAt마다 락 밖에서 호출. 포스트한 스레드에서 실행
        void setWaker(std::function<void()> fn);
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

void luau::TaskScheduler::notify() {
    std::shared_ptr<const std::function<void()>> hook;
    {
        std::scoped_lock lock(mutex);
        hook = waker;
    }
    wakeup.notify_all();
    if (hook)
        (*hook)();
}

void luau::TaskScheduler::post(Task fn, const void* owner) {
    {
        std::scoped_lock lock(mutex);
        queue.push_back({owner, std::move(fn)});
    }
    notify();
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
    {
        std::scoped_lock lock(mutex);
        timers.push_back({due, nextSeq++, owner, std::move(fn)});
        std::push_heap(timers.begin(), timers.end(), later);
    }
    notify();
}

std::size_t luau::TaskScheduler::cancelOwner(const void* owner) {
    if (!owner)
        return 0;

    // 락 밖에서 파괴: 캡처 소멸자가 post할 수 있음
    std::vector<Task> dropped;
    std::scoped_lock lock(mutex);
    std::size_t before = queue.size() + timers.size();

    for (Entry& e : queue)
        if (e.owner == owner)
            dropped.push_back(std::move(e.fn));
    for (Delayed& d : timers)
        if (d.owner == owner)
            dropped.push_back(std::move(d.fn));
    std::erase_if(queue, [&](const Entry& e) { return e.owner == owner; });
    std::erase_if(timers, [&](const Delayed& d) { return d.owner == owner; });
    std::make_heap(timers.begin(), timers.end(), later);

    std::size_t removed = before - queue.size() - timers.size();
    for (std::vector<Entry>* batch : draining)
        for (Entry& e : *batch)
            if (e.owner == owner && e.fn) {
                dropped.push_back(std::exchange(e.fn, nullptr));
                removed++;
            }

    return removed;
}

void luau::TaskScheduler::shiftTimers(Clock::duration by) {
    std::scoped_lock lock(mutex);
    for (Delayed& d : timers)
        d.due += by;
}

std::size_t luau::TaskScheduler::drain() {
    std::vector<Entry> ready;
    {
        std::scoped_lock lock(mutex);
        ready.reserve(queue.size());
        for (Entry& e : queue)
            ready.push_back(std::move(e));
        queue.clear();
        auto now = Clock::now();
        while (!timers.empty() && timers.front().due <= now) {
            std::pop_heap(timers.begin(), timers.end(), later);
            ready.push_back({timers.back().owner, std::move(timers.back().fn)});
            timers.pop_back();
        }
        draining.push_back(&ready);
    }

    // 락 밖 실행: 작업 안 post 허용
    std::size_t ran = 0;
    for (Entry& e : ready) {
        Task fn;
        {
            std::scoped_lock lock(mutex);
            fn = std::exchange(e.fn, nullptr);
        }
        if (fn) {
            run(fn);
            ran++;
        }
    }

    {
        std::scoped_lock lock(mutex);
        std::erase(draining, &ready);
    }
    return ran;
}

bool luau::TaskScheduler::hasReady() const {
    std::scoped_lock lock(mutex);
    return !queue.empty();
}

std::size_t luau::TaskScheduler::readyCount() const {
    std::scoped_lock lock(mutex);
    return queue.size();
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

void luau::TaskScheduler::wake() {
    {
        std::scoped_lock lock(mutex);
        woken = true;
    }
    wakeup.notify_all();
}

bool luau::TaskScheduler::waitUntil(Clock::time_point deadline) {
    std::unique_lock lock(mutex);
    while (true) {
        if (std::exchange(woken, false) || !queue.empty())
            return true;
        auto until = deadline;
        if (!timers.empty()) {
            if (timers.front().due <= Clock::now())
                return true;
            until = std::min(until, timers.front().due);
        }
        if (Clock::now() >= deadline)
            return false;
        wakeup.wait_until(lock, until);
    }
}

void luau::TaskScheduler::setWaker(std::function<void()> fn) {
    std::shared_ptr<const std::function<void()>> hook;
    if (fn)
        hook = std::make_shared<const std::function<void()>>(std::move(fn));
    std::scoped_lock lock(mutex);
    std::swap(waker, hook);
}
