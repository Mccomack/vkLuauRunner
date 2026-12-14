export module luau:object.instance.guiWindow;
import ui;

import std;

export namespace luau::object {
    // 그리기 스레드도 읽음: tree는 mutex를 잡고 접근
    struct GuiTree {
        ui::Tree tree;
        // 그리기 스레드가 쓰는 GuiPointer 사본
        ui::Pointer pointer;
        std::mutex mutex;
    };

    // 메인 스레드에서만 접근
    struct GuiPointer {
        ui::NodeId hovered;
        ui::NodeId pressed;
        // 마지막 포인터 위치(논리)
        float x = 0.0f;
        float y = 0.0f;
    };

    // Instance가 창에 요구하는 것. 메인 스레드에서만 호출
    class GuiWindow {
       public:
        virtual GuiTree& gui() = 0;
        virtual GuiPointer& guiPointer() = 0;
        virtual bool pointerInside() const = 0;
        // 닫힌 창에는 GUI를 붙일 수 없음
        virtual bool guiClosed() const = 0;
        virtual void requestClose(bool force = false) = 0;
        // 창이 닫히거나 파괴될 때 한 번씩. key가 같으면 교체
        virtual void setGuiCloseHook(
            const void* key,
            std::function<void()> fn
        ) = 0;
        virtual void removeGuiCloseHook(const void* key) = 0;

       protected:
        ~GuiWindow() = default;
    };
}
