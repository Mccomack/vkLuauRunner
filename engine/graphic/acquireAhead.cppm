export module graphic:acquireAhead;

import std;

// 스왑체인 이미지 획득을 메인과 획득 스레드가 주고받는 소유권 토큰.
// 락 순서: renderMutex 다음 토큰. 획득 스레드는 renderMutex 금지
export namespace graphic::acquire {
    enum class Phase : std::uint8_t {
        MainOwned,
        Pending,
        Acquiring,
        Ready,
        OutOfDate,
        Stopped
    };

    enum class Outcome : std::uint8_t { Acquired, NotReady, Timeout, OutOfDate };

    struct Result {
        Outcome outcome;
        std::uint32_t imageIndex = 0;
    };

    struct Image {
        std::uint32_t index;
    };
    struct SwapchainOutOfDate {};
    using Taken = std::variant<Image, SwapchainOutOfDate>;

    class Token {
       public:
        using Clock = std::chrono::steady_clock;

        // wake: Ready나 OutOfDate가 되면 토큰 락 밖에서 획득 스레드가 부름
        explicit Token(std::function<void()> wake = {});

        Phase phase() const;

        // 획득 스레드. Pending을 가져가면 true, 정지면 false
        bool waitToAcquire();
        // 획득 스레드. waitToAcquire가 true였을 때만
        void finishAcquire(Result result);

        // 메인. Ready나 OutOfDate를 가져가 MainOwned로
        std::optional<Taken> waitReady(Clock::time_point deadline);
        std::optional<Taken> tryTake();
        // 메인. MainOwned일 때만 Pending으로
        bool release();

        // 메인. 획득 중이면 끝날 때까지 막힘. 얻어 둔 채 버린 이미지 반환
        std::optional<std::uint32_t> invalidate();
        // invalidate와 같은 대기. 이후 모든 전이 거부
        std::optional<std::uint32_t> stop();

       private:
        std::optional<Taken> takeLocked();
        std::optional<std::uint32_t> reclaimLocked(
            std::unique_lock<std::mutex>& lock,
            Phase next
        );

        std::function<void()> wake;
        mutable std::mutex mutex;
        std::condition_variable changed;
        Phase current = Phase::MainOwned;
        std::uint32_t readyIndex = 0;
    };
}

using graphic::acquire::Outcome;
using graphic::acquire::Phase;
using graphic::acquire::Taken;
using graphic::acquire::Token;

Token::Token(std::function<void()> wake) : wake(std::move(wake)) {}

Phase Token::phase() const {
    std::scoped_lock lock(mutex);
    return current;
}

bool Token::waitToAcquire() {
    std::unique_lock lock(mutex);
    changed.wait(lock, [this] {
        return current == Phase::Pending || current == Phase::Stopped;
    });
    if (current == Phase::Stopped)
        return false;
    current = Phase::Acquiring;
    return true;
}

void Token::finishAcquire(Result result) {
    bool handedOver = false;
    {
        std::scoped_lock lock(mutex);
        if (current != Phase::Acquiring)
            return;
        switch (result.outcome) {
            case Outcome::Acquired:
                current = Phase::Ready;
                readyIndex = result.imageIndex;
                handedOver = true;
                break;
            case Outcome::OutOfDate:
                current = Phase::OutOfDate;
                handedOver = true;
                break;
            case Outcome::NotReady:
            case Outcome::Timeout:
                current = Phase::Pending;
                break;
        }
    }
    changed.notify_all();
    if (handedOver && wake)
        wake();
}

std::optional<Taken> Token::takeLocked() {
    if (current == Phase::Ready) {
        current = Phase::MainOwned;
        return graphic::acquire::Image{readyIndex};
    }
    if (current == Phase::OutOfDate) {
        current = Phase::MainOwned;
        return graphic::acquire::SwapchainOutOfDate{};
    }
    return std::nullopt;
}

std::optional<Taken> Token::waitReady(Clock::time_point deadline) {
    std::unique_lock lock(mutex);
    changed.wait_until(lock, deadline, [this] {
        return current == Phase::Ready || current == Phase::OutOfDate ||
               current == Phase::Stopped;
    });
    return takeLocked();
}

std::optional<Taken> Token::tryTake() {
    std::scoped_lock lock(mutex);
    return takeLocked();
}

bool Token::release() {
    {
        std::scoped_lock lock(mutex);
        if (current != Phase::MainOwned)
            return false;
        current = Phase::Pending;
    }
    changed.notify_all();
    return true;
}

std::optional<std::uint32_t> Token::reclaimLocked(
    std::unique_lock<std::mutex>& lock,
    Phase next
) {
    changed.wait(lock, [this] { return current != Phase::Acquiring; });
    if (current == Phase::Stopped)
        return std::nullopt;
    std::optional<std::uint32_t> discarded;
    if (current == Phase::Ready)
        discarded = readyIndex;
    current = next;
    return discarded;
}

std::optional<std::uint32_t> Token::invalidate() {
    std::unique_lock lock(mutex);
    return reclaimLocked(lock, Phase::MainOwned);
}

std::optional<std::uint32_t> Token::stop() {
    std::optional<std::uint32_t> discarded;
    {
        std::unique_lock lock(mutex);
        discarded = reclaimLocked(lock, Phase::Stopped);
    }
    changed.notify_all();
    return discarded;
}
