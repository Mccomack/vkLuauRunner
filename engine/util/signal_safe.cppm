export module signal_safe;

import std;

export template <typename... Args>
class SafeSignal {
   public:
    using Callback = std::function<void(Args...)>;
    using Id = std::uint64_t;

   private:
    // 끊긴 뒤에도 실행 중인 fire가 쥔 동안 유지. 마지막 해제 스레드에서 소멸
    struct Slot {
        Id id;
        Callback fn;
        std::atomic<bool> alive{true};

        Slot(Id id_, Callback fn_)
            : id(id_),
              fn(std::move(fn_)) {}
    };

    using SlotList = std::vector<std::shared_ptr<Slot>>;

    // mutex는 목록 교체에만. 콜백 실행 중에는 잡지 않음
    struct State {
        mutable std::mutex mutex;
        std::shared_ptr<const SlotList> slots =
            std::make_shared<const SlotList>();
        Id nextId = 1;

        Id add(Callback cb) {
            std::shared_ptr<const SlotList> old;
            Id id;
            {
                std::lock_guard lock(mutex);
                id = nextId++;
                auto next = std::make_shared<SlotList>(*slots);
                next->push_back(std::make_shared<Slot>(id, std::move(cb)));
                old = std::exchange(slots, std::move(next));
            }
            return id;
        }

        void remove(Id id) {
            std::shared_ptr<const SlotList> old;
            {
                std::lock_guard lock(mutex);

                auto it = std::ranges::find(*slots, id, [](const auto& s) {
                    return s->id;
                });
                if (it == slots->end())
                    return;

                (*it)->alive.store(false, std::memory_order_release);

                auto next = std::make_shared<SlotList>();
                next->reserve(slots->size() - 1);
                for (const auto& s : *slots)
                    if (s->id != id)
                        next->push_back(s);

                old = std::exchange(slots, std::move(next));
            }
        }

        std::shared_ptr<const SlotList> snapshot() const {
            std::lock_guard lock(mutex);
            return slots;
        }
    };

    std::shared_ptr<State> state = std::make_shared<State>();

   public:
    class Connection {
       private:
        std::weak_ptr<State> state;
        Id id = 0;

       public:
        Connection() noexcept = default;
        Connection(std::weak_ptr<State> state_, Id id_) noexcept
            : state(std::move(state_)),
              id(id_) {}

        Connection(const Connection&) = delete;
        Connection& operator=(const Connection&) = delete;
        Connection(Connection&&) noexcept = default;

        Connection& operator=(Connection&& other) noexcept {
            if (this != &other) {
                disconnect();
                state = std::move(other.state);
                id = other.id;
            }
            return *this;
        }

        ~Connection() { disconnect(); }

        // 기다리지 않음: 다른 스레드에서 이미 시작된 호출은 계속될 수 있음
        void disconnect() {
            if (auto s = state.lock())
                s->remove(id);
            state.reset();
        }
    };

    SafeSignal() = default;
    SafeSignal(const SafeSignal&) = delete;
    SafeSignal& operator=(const SafeSignal&) = delete;
    SafeSignal(SafeSignal&&) = delete;
    SafeSignal& operator=(SafeSignal&&) = delete;

    // 콜백은 여러 스레드에서 동시에, 끊긴 직후에도 불릴 수 있음
    [[nodiscard]] Connection connect(Callback callback) {
        return Connection(state, state->add(std::move(callback)));
    }

    // owner가 살아 있을 때만 호출. 호출 동안 owner를 잡아 둠
    template <typename T, typename F>
    [[nodiscard]] Connection connect(std::weak_ptr<T> owner, F fn) {
        return connect(
            [owner = std::move(owner), fn = std::move(fn)](Args... args) {
                if (auto self = owner.lock())
                    std::invoke(fn, *self, std::forward<Args>(args)...);
            }
        );
    }

    void fire(Args... args) const {
        auto list = state->snapshot();
        for (const auto& slot : *list)
            if (slot->alive.load(std::memory_order_acquire))
                slot->fn(args...);
    }
};
