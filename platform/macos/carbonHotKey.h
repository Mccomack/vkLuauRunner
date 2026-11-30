#ifndef VKLR_CARBON_HOTKEY_H
#define VKLR_CARBON_HOTKEY_H

#ifdef __cplusplus
extern "C" {
#endif

// Carbon RegisterEventHotKey: 접근성 권한 없이 동작. 메인 스레드 전용
typedef void (*VkHotKeyFn)(int id);

enum {
    VK_HOTKEY_MOD_CTRL = 1,
    VK_HOTKEY_MOD_SHIFT = 2,
    VK_HOTKEY_MOD_ALT = 4,
    VK_HOTKEY_MOD_META = 8
};

// 처음 한 번 처리기를 설치. 실패하면 0
int vkHotKeyInit(VkHotKeyFn onPressed);

// key는 menu::parseShortcut의 키 이름. 모르는 키나 OS 거부는 0
int vkHotKeyRegister(int id, const char* key, unsigned modifiers);
void vkHotKeyUnregister(int id);

#ifdef __cplusplus
}
#endif

#endif
