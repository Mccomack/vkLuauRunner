export module signal;

import std;

export template <typename... Args>
class Signal {
   public:
    using Callback = std::function<void(Args...)>;
    using Id = std::uint64_t;

   private:
    struct State {
        struct Slot {
            Id id;
            Callback fn;
            // fire 중 해제: 실행 중일 수 있는 fn은 compact까지 유지
            bool removed = false;
        };

        // fire 중 push_back 해도 실행 중인 요소의 참조 유지. deque는 첫
        // 연결에 블록 하나(4KB)를 잡아 Instance마다 쓰기에 큼
        std::list<Slot> slots;
        Id nextId = 1;
        int firing = 0;
        bool dirty = false;

        void remove(Id id) {
            auto it = std::ranges::find(slots, id, &Slot::id);
            if (it == slots.end())
                return;

            if (firing > 0) {
                it->removed = true;
                dirty = true;
            } else {
                slots.erase(it);
            }
        }

        void compact() {
            if (firing == 0 && dirty) {
                std::erase_if(slots, [](const Slot& s) { return s.removed; });
                dirty = false;
            }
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

        void disconnect() {
            if (auto s = state.lock())
                s->remove(id);
            state.reset();
        }
    };

    Signal() = default;
    Signal(const Signal&) = delete;
    Signal& operator=(const Signal&) = delete;
    Signal(Signal&&) = delete;
    Signal& operator=(Signal&&) = delete;

    [[nodiscard]] Connection connect(Callback callback) {
        Id id = state->nextId++;
        state->slots.push_back({id, std::move(callback)});
        return Connection(state, id);
    }

    void fire(Args... args) const {
        auto s = state;  // 콜백 안에서 Signal이 파괴돼도 State는 유지
        const auto count =
            s->slots.size();  // fire 중 새로 연결된 건 이번엔 호출 안 함

        ++s->firing;
        struct Guard {
            State& s;
            ~Guard() {
                --s.firing;
                s.compact();
            }
        } guard{*s};

        auto it = s->slots.begin();
        for (std::size_t i = 0; i < count; ++i, ++it) {
            if (!it->removed && it->fn)
                it->fn(args...);
        }
    }
};
