export module graphic:imageSlots;

import std;

export namespace graphic::image {
    // 축출한 슬롯은 축출 때 제출 번호 이하가 모두 끝나야 다시 씀
    class SlotLru {
       public:
        explicit SlotLru(std::uint32_t capacity);

        std::uint32_t live() const { return liveCount; }
        std::uint32_t pending() const { return pendingCount; }
        bool isLive(std::uint32_t slot) const;

        // 빈 슬롯을 가장 최근에 쓴 살아 있는 슬롯으로
        std::optional<std::uint32_t> take();
        void touch(std::uint32_t slot);
        // take로 얻었지만 GPU가 쓰기 전에 포기한 슬롯
        void cancel(std::uint32_t slot);
        // 가장 오래 쓰지 않은 살아 있는 슬롯을 해제 대기로
        std::optional<std::uint32_t> evict(std::uint64_t submitted);
        // completed 이하에서 축출된 슬롯을 비우고 돌려줌
        std::vector<std::uint32_t> reclaim(std::uint64_t completed);

       private:
        enum class State : std::uint8_t { Free, Live, Pending };

        std::vector<State> state;
        std::vector<std::uint64_t> lastUse;
        std::vector<std::uint64_t> evictedAt;
        std::uint64_t tick = 0;
        std::uint32_t liveCount = 0;
        std::uint32_t pendingCount = 0;
    };
}

using graphic::image::SlotLru;

SlotLru::SlotLru(std::uint32_t capacity)
    : state(capacity, State::Free),
      lastUse(capacity, 0),
      evictedAt(capacity, 0) {}

bool SlotLru::isLive(std::uint32_t slot) const {
    return slot < state.size() && state[slot] == State::Live;
}

std::optional<std::uint32_t> SlotLru::take() {
    auto it = std::ranges::find(state, State::Free);
    if (it == state.end())
        return std::nullopt;
    auto slot = static_cast<std::uint32_t>(it - state.begin());
    *it = State::Live;
    liveCount++;
    lastUse[slot] = ++tick;
    return slot;
}

void SlotLru::touch(std::uint32_t slot) {
    if (isLive(slot))
        lastUse[slot] = ++tick;
}

void SlotLru::cancel(std::uint32_t slot) {
    if (isLive(slot)) {
        state[slot] = State::Free;
        liveCount--;
    }
}

std::optional<std::uint32_t> SlotLru::evict(std::uint64_t submitted) {
    std::optional<std::uint32_t> oldest;
    for (std::uint32_t i = 0; i < state.size(); i++)
        if (state[i] == State::Live &&
            (!oldest || lastUse[i] < lastUse[*oldest]))
            oldest = i;
    if (oldest) {
        state[*oldest] = State::Pending;
        evictedAt[*oldest] = submitted;
        liveCount--;
        pendingCount++;
    }
    return oldest;
}

std::vector<std::uint32_t> SlotLru::reclaim(std::uint64_t completed) {
    std::vector<std::uint32_t> out;
    for (std::uint32_t i = 0; i < state.size(); i++)
        if (state[i] == State::Pending && evictedAt[i] <= completed) {
            state[i] = State::Free;
            pendingCount--;
            out.push_back(i);
        }
    return out;
}
