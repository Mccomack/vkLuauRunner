export module lastResizeDraw;

import std;

export namespace app {
    struct DrawSize {
        std::pair<std::uint32_t, std::uint32_t> pixel;
        std::pair<int, int> logical;
    };

    // 크기 변경 감시자가 그린 화면. 그 뒤 화면을 바꿀 일이 생기면 forget
    class LastResizeDraw {
        static constexpr std::uint64_t kNone = ~std::uint64_t{0};
        // 감시자가 다른 스레드여도 크기 넷이 한 번에 읽히게 한 칸에 묶음
        std::atomic<std::uint64_t> drawn{kNone};

        // 축마다 16비트, 0xFFFE에서 자름: Vulkan 표면 한도보다 넉넉하고
        // kNone과 겹치지 않음
        static std::uint64_t pack(const DrawSize& size) {
            auto field = [](std::int64_t v) {
                return static_cast<std::uint64_t>(
                    std::clamp<std::int64_t>(v, 0, 0xFFFE)
                );
            };
            return field(size.pixel.first) << 48 |
                   field(size.pixel.second) << 32 |
                   field(size.logical.first) << 16 | field(size.logical.second);
        }

       public:
        void record(const DrawSize& size) { drawn = pack(size); }
        void forget() { drawn = kNone; }
        bool covers(const DrawSize& now) const { return drawn == pack(now); }
    };
}
