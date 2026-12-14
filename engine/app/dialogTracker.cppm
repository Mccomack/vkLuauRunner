export module dialogTracker;
import logger;

import std;

// 파일 대화상자가 돌아올 때까지 부모 창 파괴 지연. 흐름은 docs/architecture.md
export class DialogTracker {
   public:
    using Clock = std::chrono::steady_clock;
    using Ticket = std::uint64_t;
    // 메인 스레드. 안에서 returned가 동기로 불릴 수 있음
    using Dismiss = std::function<void(void* parent)>;

    static constexpr Clock::duration kRetry = std::chrono::milliseconds(100);

    // patience가 nullopt면 돌아올 때까지 기다림
    DialogTracker(Dismiss dismiss, std::optional<Clock::duration> patience)
        : dismiss(std::move(dismiss)), patience(patience) {}

    // 메인 스레드. 대화상자를 띄우기 직전
    Ticket opened(void* parent) {
        std::scoped_lock lock(mutex);
        Ticket t = next++;
        open.emplace(t, parent);
        return t;
    }

    // 아무 스레드. 대화상자 콜백 끝에서 한 번. 포기한 표는 무시
    void returned(Ticket ticket) {
        std::scoped_lock lock(mutex);
        open.erase(ticket);
    }

    // 메인 스레드. false면 닫기를 요청한 상태: 다음 루프에서 다시 호출
    bool release(void* parent, Clock::time_point now) {
        auto it = waiting.find(parent);
        if (!busy(parent)) {
            if (it != waiting.end())
                waiting.erase(it);
            return true;
        }

        if (it == waiting.end()) {
            it = waiting.emplace(parent, Wait{now, now}).first;
        } else if (patience && now - it->second.since >= *patience) {
            abandon(parent);
            waiting.erase(it);
            Logger::Log(
                "file dialog did not close; destroying its window anyway",
                "Warn"
            );
            return true;
        }

        if (now >= it->second.nextDismiss) {
            it->second.nextDismiss = now + kRetry;
            dismiss(parent);
        }
        return false;
    }

    // 메인 스레드
    bool releasing() const { return !waiting.empty(); }

   private:
    struct Wait {
        Clock::time_point since;
        Clock::time_point nextDismiss;
    };

    Dismiss dismiss;
    std::optional<Clock::duration> patience;

    // 콜백 스레드와 공유
    std::mutex mutex;
    std::unordered_map<Ticket, void*> open;
    Ticket next = 1;

    // 메인 스레드에서만 접근
    std::unordered_map<void*, Wait> waiting;

    bool busy(void* parent) {
        std::scoped_lock lock(mutex);
        return std::ranges::any_of(open, [&](const auto& e) {
            return e.second == parent;
        });
    }

    // 창 주소가 재사용돼도 늦은 returned가 새 창에 닿지 않게 표를 버림
    void abandon(void* parent) {
        std::scoped_lock lock(mutex);
        std::erase_if(open, [&](const auto& e) { return e.second == parent; });
    }
};
