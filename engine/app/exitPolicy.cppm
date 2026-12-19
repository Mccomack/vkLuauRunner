export module exitPolicy;

export namespace app {
    // 창을 한 번이라도 띄웠으면 마지막 창이 닫힐 때, 아니면 예약 작업이
    // 다 끝날 때 종료
    class ExitPolicy {
        bool everHadWindow = false;

       public:
        // 같은 바퀴 안에 열리고 닫혀 update가 못 본 창도 셈
        void windowOpened() { everHadWindow = true; }

        bool update(bool liveWindow, bool pendingTasks) {
            if (liveWindow) {
                everHadWindow = true;
                return false;
            }
            return everHadWindow || !pendingTasks;
        }
    };
}
