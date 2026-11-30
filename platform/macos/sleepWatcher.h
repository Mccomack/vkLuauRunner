#ifndef VKLR_SLEEP_WATCHER_H
#define VKLR_SLEEP_WATCHER_H

#ifdef __cplusplus
extern "C" {
#endif

// NSWorkspace 절전과 복귀 알림. 콜백은 메인 스레드에서 불림
typedef void* VkSleepWatcher;
typedef void (*VkSleepFn)(int willSleep);

VkSleepWatcher vkSleepWatcherStart(VkSleepFn onChange);
void vkSleepWatcherStop(VkSleepWatcher watcher);

#ifdef __cplusplus
}
#endif

#endif
