#ifndef VKLR_COCOA_MENU_H
#define VKLR_COCOA_MENU_H

#ifdef __cplusplus
extern "C" {
#endif

// 창 하나의 메뉴바. 맨 앞에 앱 메뉴(About, Hide, Quit)가 자동으로 붙음.
// 메인 스레드 전용
typedef void* VkCocoaMenu;
typedef void* VkCocoaSubmenu;

typedef void (*VkCocoaClickFn)(void* user, int tag);

// 수정자 비트
enum {
    VK_COCOA_MOD_CTRL = 1,
    VK_COCOA_MOD_SHIFT = 2,
    VK_COCOA_MOD_ALT = 4,
    VK_COCOA_MOD_META = 8
};

// 항목을 누르면 onClick(user, tag)
VkCocoaMenu vkCocoaMenuNew(VkCocoaClickFn onClick, void* user);

// 최상위 메뉴(File 등)를 추가하고 그 안에 항목을 넣을 핸들을 돌려줌
VkCocoaSubmenu vkCocoaMenuAddSubmenu(VkCocoaMenu menu, VkCocoaSubmenu parent,
                                     const char* title);

// key는 소문자 한 글자나 Enter, F5, ArrowUp 같은 이름. 없으면 NULL
void vkCocoaMenuAddItem(VkCocoaMenu menu, VkCocoaSubmenu parent, int tag,
                        const char* title, int check, int enabled, int checked,
                        const char* key, unsigned modifiers);
void vkCocoaMenuAddSeparator(VkCocoaMenu menu, VkCocoaSubmenu parent);

void vkCocoaMenuUpdate(VkCocoaMenu menu, int tag, const char* title,
                       int enabled, int checked);

// 이 메뉴바를 앱 메뉴바로 씀. NULL이면 SDL이 만든 기본 메뉴로 복원
void vkCocoaMenuActivate(VkCocoaMenu menu);

// 앱 메뉴바였다면 기본 메뉴로 복원하고 해제
void vkCocoaMenuFree(VkCocoaMenu menu);

// 앱 메뉴가 없는 팝업용 빈 메뉴. 항목은 vkCocoaMenuRoot에 넣음
VkCocoaMenu vkCocoaPopupNew(VkCocoaClickFn onClick, void* user);
VkCocoaSubmenu vkCocoaMenuRoot(VkCocoaMenu menu);

// nsWindow의 내용 영역 (x, y)(논리, 좌상단 기준)에 띄우고 닫힐 때까지 대기.
// 항목을 골랐으면 1. 고른 항목의 onClick은 돌아오기 전이나 뒤에 옴
int vkCocoaPopUp(VkCocoaMenu menu, void* nsWindow, float x, float y);

// 모든 앱 메뉴(SDL 기본 메뉴 포함)의 About 항목. title이 NULL이면 원래 제목과
// 기본 About 패널, 아니면 그 제목으로 보이고 누르면 onClick
typedef void (*VkCocoaAboutFn)(void);
void vkCocoaSetAbout(const char* title, VkCocoaAboutFn onClick);

// 모든 앱 메뉴(SDL 기본 메뉴 포함)의 About 아래에 Profiler 항목. 누르면 onClick
typedef void (*VkCocoaProfilerFn)(void);
void vkCocoaSetProfiler(VkCocoaProfilerFn onClick);

#ifdef __cplusplus
}
#endif

#endif
