#ifndef VKLR_COCOA_NOTIFY_H
#define VKLR_COCOA_NOTIFY_H

#ifdef __cplusplus
extern "C" {
#endif

enum {
    VK_COCOA_NOTIFY_CLICKED = 1,
    VK_COCOA_NOTIFY_CLOSED = 2
};

// 아무 스레드에서나 불림
typedef void (*VkCocoaNotifyFn)(int id, int kind);

enum {
    // 번들 앱: UNUserNotificationCenter, 클릭과 닫힘을 알림
    VK_COCOA_NOTIFY_CENTER = 1,
    // 번들이 아니거나 센터를 못 씀: osascript, 사건 없음
    VK_COCOA_NOTIFY_SCRIPT = 2
};

// 메인 스레드에서 한 번. 고른 방식을 돌려줌
int vkCocoaNotifyInit(VkCocoaNotifyFn onEvent);
int vkCocoaNotifyMode(void);

// 성공하면 0. 문자열은 올바른 UTF-8
int vkCocoaNotifyShow(int id, const char* title, const char* subtitle,
                      const char* body, int silent);
void vkCocoaNotifyClose(int id);

#ifdef __cplusplus
}
#endif

#endif
