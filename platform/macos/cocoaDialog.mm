#import <Cocoa/Cocoa.h>

#include "cocoaDialog.h"

void vkCocoaEndSheet(void* nsWindow) {
    NSWindow* window = (__bridge NSWindow*)nsWindow;
    NSWindow* sheet = window.attachedSheet;
    if (sheet)
        [window endSheet:sheet returnCode:NSModalResponseCancel];
}
