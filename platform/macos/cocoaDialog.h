#ifndef VKLR_COCOA_DIALOG_H
#define VKLR_COCOA_DIALOG_H

#ifdef __cplusplus
extern "C" {
#endif

// 메인 스레드. nsWindow에 붙은 시트를 취소로 끝냄. 시트가 없으면 아무것도 안 함
void vkCocoaEndSheet(void* nsWindow);

#ifdef __cplusplus
}
#endif

#endif
