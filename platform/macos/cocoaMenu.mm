#import <Cocoa/Cocoa.h>

#include "cocoaMenu.h"

@interface VkMenuHandle : NSObject
@property(strong) NSMenu* mainMenu;
@property(assign) VkCocoaClickFn onClick;
@property(assign) void* user;
- (void)itemClicked:(NSMenuItem*)sender;
@end

@implementation VkMenuHandle
- (void)itemClicked:(NSMenuItem*)sender {
    if (self.onClick)
        self.onClick(self.user, (int)sender.tag);
}
@end

// SDL이 만든 메뉴: 메뉴가 없는 창이 포커스를 얻으면 복원
static NSMenu* gDefaultMenu = nil;

@interface VkAboutTarget : NSObject
- (void)aboutClicked:(id)sender;
@end

// nil이면 기본 About 패널
static NSString* gAboutTitle = nil;
static VkCocoaAboutFn gAboutFn = nullptr;
// About 항목 -> 원래 제목. 메뉴가 해제되면 항목도 빠짐
static NSMapTable<NSMenuItem*, NSString*>* gAboutItems = nil;

@implementation VkAboutTarget
- (void)aboutClicked:(id)sender {
    if (gAboutTitle && gAboutFn)
        gAboutFn();
    else
        [NSApp orderFrontStandardAboutPanel:sender];
}
@end

static VkAboutTarget* aboutTarget() {
    static VkAboutTarget* target = [[VkAboutTarget alloc] init];
    return target;
}

static VkCocoaProfilerFn gProfilerFn = nullptr;

@interface VkProfilerTarget : NSObject
- (void)profilerClicked:(id)sender;
@end

@implementation VkProfilerTarget
- (void)profilerClicked:(id)sender {
    (void)sender;
    if (gProfilerFn)
        gProfilerFn();
}
@end

static VkProfilerTarget* profilerTarget() {
    static VkProfilerTarget* target = [[VkProfilerTarget alloc] init];
    return target;
}

// About 바로 아래. 이미 있으면 그대로
static void addProfilerItem(NSMenu* appMenu) {
    if (!gProfilerFn || !appMenu)
        return;
    for (NSMenuItem* item in appMenu.itemArray)
        if (item.target == profilerTarget())
            return;

    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:@"Profiler"
                                                  action:@selector(profilerClicked:)
                                           keyEquivalent:@""];
    item.target = profilerTarget();
    NSInteger at = appMenu.numberOfItems > 0 ? 1 : 0;
    [appMenu insertItem:item atIndex:at];
}

static void adoptAboutItem(NSMenuItem* item) {
    if (!gAboutItems)
        gAboutItems = [NSMapTable weakToStrongObjectsMapTable];
    if (![gAboutItems objectForKey:item])
        [gAboutItems setObject:item.title forKey:item];

    item.target = aboutTarget();
    item.action = @selector(aboutClicked:);
    item.title = gAboutTitle ?: [gAboutItems objectForKey:item];
}

// SDL 기본 메뉴의 About도 같은 규칙을 따르게
static void adoptDefaultAbout() {
    if (!gDefaultMenu)
        gDefaultMenu = [NSApp mainMenu];
    NSMenu* appMenu = gDefaultMenu.itemArray.firstObject.submenu;
    for (NSMenuItem* item in appMenu.itemArray)
        if (item.action == @selector(orderFrontStandardAboutPanel:) ||
            item.target == aboutTarget())
            adoptAboutItem(item);
}

static VkMenuHandle* handleOf(VkCocoaMenu menu) {
    return (__bridge VkMenuHandle*)menu;
}

static NSString* str(const char* s) {
    NSString* out = s ? [NSString stringWithUTF8String:s] : nil;
    return out ? out : @"";
}

static NSString* keyEquivalent(const char* key) {
    if (!key || !*key)
        return @"";

    NSString* name = str(key);
    if (name.length == 1)
        return name;

    unichar c = 0;
    if ([name isEqualToString:@"Enter"]) c = 0x0D;
    else if ([name isEqualToString:@"Tab"]) c = 0x09;
    else if ([name isEqualToString:@"Space"]) c = ' ';
    else if ([name isEqualToString:@"Escape"]) c = 0x1B;
    else if ([name isEqualToString:@"Backspace"]) c = NSBackspaceCharacter;
    else if ([name isEqualToString:@"Delete"]) c = NSDeleteFunctionKey;
    else if ([name isEqualToString:@"Home"]) c = NSHomeFunctionKey;
    else if ([name isEqualToString:@"End"]) c = NSEndFunctionKey;
    else if ([name isEqualToString:@"PageUp"]) c = NSPageUpFunctionKey;
    else if ([name isEqualToString:@"PageDown"]) c = NSPageDownFunctionKey;
    else if ([name isEqualToString:@"ArrowUp"]) c = NSUpArrowFunctionKey;
    else if ([name isEqualToString:@"ArrowDown"]) c = NSDownArrowFunctionKey;
    else if ([name isEqualToString:@"ArrowLeft"]) c = NSLeftArrowFunctionKey;
    else if ([name isEqualToString:@"ArrowRight"]) c = NSRightArrowFunctionKey;
    else if ([name hasPrefix:@"F"] && name.length >= 2) {
        int n = [[name substringFromIndex:1] intValue];
        if (n >= 1 && n <= 12)
            c = (unichar)(NSF1FunctionKey + n - 1);
    }

    return c ? [NSString stringWithCharacters:&c length:1] : @"";
}

static NSEventModifierFlags modifierMask(unsigned mods) {
    NSEventModifierFlags flags = 0;
    if (mods & VK_COCOA_MOD_CTRL) flags |= NSEventModifierFlagControl;
    if (mods & VK_COCOA_MOD_SHIFT) flags |= NSEventModifierFlagShift;
    if (mods & VK_COCOA_MOD_ALT) flags |= NSEventModifierFlagOption;
    if (mods & VK_COCOA_MOD_META) flags |= NSEventModifierFlagCommand;
    return flags;
}

static NSMenuItem* findByTag(NSMenu* menu, NSInteger tag) {
    for (NSMenuItem* item in menu.itemArray) {
        if (item.submenu) {
            NSMenuItem* found = findByTag(item.submenu, tag);
            if (found)
                return found;
        } else if (item.tag == tag) {
            return item;
        }
    }
    return nil;
}

static void addApplicationMenu(NSMenu* mainMenu) {
    NSString* appName = [[NSProcessInfo processInfo] processName];

    NSMenu* appMenu = [[NSMenu alloc] initWithTitle:appName];
    NSMenuItem* about =
        [appMenu addItemWithTitle:[@"About " stringByAppendingString:appName]
                           action:nil
                    keyEquivalent:@""];
    adoptAboutItem(about);
    addProfilerItem(appMenu);
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:[@"Hide " stringByAppendingString:appName]
                       action:@selector(hide:)
                keyEquivalent:@"h"];

    NSMenuItem* hideOthers =
        [appMenu addItemWithTitle:@"Hide Others"
                           action:@selector(hideOtherApplications:)
                    keyEquivalent:@"h"];
    hideOthers.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagOption;

    [appMenu addItemWithTitle:@"Show All"
                       action:@selector(unhideAllApplications:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:[@"Quit " stringByAppendingString:appName]
                       action:@selector(terminate:)
                keyEquivalent:@"q"];

    NSMenuItem* appItem = [[NSMenuItem alloc] initWithTitle:appName
                                                     action:nil
                                              keyEquivalent:@""];
    appItem.submenu = appMenu;
    [mainMenu addItem:appItem];
}

extern "C" {

VkCocoaMenu vkCocoaMenuNew(VkCocoaClickFn onClick, void* user) {
    adoptDefaultAbout();

    VkMenuHandle* handle = [[VkMenuHandle alloc] init];
    handle.mainMenu = [[NSMenu alloc] initWithTitle:@""];
    handle.onClick = onClick;
    handle.user = user;
    addApplicationMenu(handle.mainMenu);
    return (__bridge_retained void*)handle;
}

VkCocoaSubmenu vkCocoaMenuAddSubmenu(VkCocoaMenu menu, VkCocoaSubmenu parent,
                                     const char* title) {
    VkMenuHandle* handle = handleOf(menu);
    NSMenu* container = parent ? (__bridge NSMenu*)parent : handle.mainMenu;

    NSMenu* submenu = [[NSMenu alloc] initWithTitle:str(title)];
    submenu.autoenablesItems = NO;

    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:str(title)
                                                  action:nil
                                           keyEquivalent:@""];
    item.submenu = submenu;
    [container addItem:item];

    // 컨테이너가 강하게 쥐고 있어서 호출 쪽은 빌려 쓰기만 함
    return (__bridge void*)submenu;
}

void vkCocoaMenuAddItem(VkCocoaMenu menu, VkCocoaSubmenu parent, int tag,
                        const char* title, int check, int enabled, int checked,
                        const char* key, unsigned modifiers) {
    VkMenuHandle* handle = handleOf(menu);
    NSMenu* container = (__bridge NSMenu*)parent;

    NSMenuItem* item = [[NSMenuItem alloc] initWithTitle:str(title)
                                                  action:@selector(itemClicked:)
                                           keyEquivalent:keyEquivalent(key)];
    item.target = handle;
    item.tag = tag;
    item.enabled = enabled != 0;
    item.state = (check && checked) ? NSControlStateValueOn
                                    : NSControlStateValueOff;
    item.keyEquivalentModifierMask = modifierMask(modifiers);
    [container addItem:item];
}

void vkCocoaMenuAddSeparator(VkCocoaMenu menu, VkCocoaSubmenu parent) {
    (void)menu;
    [(__bridge NSMenu*)parent addItem:[NSMenuItem separatorItem]];
}

void vkCocoaMenuUpdate(VkCocoaMenu menu, int tag, const char* title,
                       int enabled, int checked) {
    NSMenuItem* item = findByTag(handleOf(menu).mainMenu, tag);
    if (!item)
        return;

    item.title = str(title);
    item.enabled = enabled != 0;
    item.state = checked ? NSControlStateValueOn : NSControlStateValueOff;
}

void vkCocoaMenuActivate(VkCocoaMenu menu) {
    NSMenu* target = menu ? handleOf(menu).mainMenu : gDefaultMenu;
    if (target && [NSApp mainMenu] != target)
        [NSApp setMainMenu:target];
}

void vkCocoaMenuFree(VkCocoaMenu menu) {
    if (!menu)
        return;

    VkMenuHandle* handle = (__bridge_transfer VkMenuHandle*)menu;
    if ([NSApp mainMenu] == handle.mainMenu && gDefaultMenu)
        [NSApp setMainMenu:gDefaultMenu];
}

}

extern "C" {

VkCocoaMenu vkCocoaPopupNew(VkCocoaClickFn onClick, void* user) {
    VkMenuHandle* handle = [[VkMenuHandle alloc] init];
    handle.mainMenu = [[NSMenu alloc] initWithTitle:@""];
    handle.mainMenu.autoenablesItems = NO;
    handle.onClick = onClick;
    handle.user = user;
    return (__bridge_retained void*)handle;
}

VkCocoaSubmenu vkCocoaMenuRoot(VkCocoaMenu menu) {
    return (__bridge void*)handleOf(menu).mainMenu;
}

int vkCocoaPopUp(VkCocoaMenu menu, void* nsWindow, float x, float y) {
    NSWindow* window = (__bridge NSWindow*)nsWindow;
    NSView* view = window.contentView;
    if (!view)
        return 0;

    NSPoint at = NSMakePoint(x, view.isFlipped ? y : view.bounds.size.height - y);
    return [handleOf(menu).mainMenu popUpMenuPositioningItem:nil
                                                  atLocation:at
                                                      inView:view]
               ? 1
               : 0;
}

void vkCocoaSetAbout(const char* title, VkCocoaAboutFn onClick) {
    gAboutTitle = title ? str(title) : nil;
    gAboutFn = onClick;

    adoptDefaultAbout();
    for (NSMenuItem* item in [[gAboutItems keyEnumerator] allObjects])
        adoptAboutItem(item);
}

void vkCocoaSetProfiler(VkCocoaProfilerFn onClick) {
    gProfilerFn = onClick;

    if (!gDefaultMenu)
        gDefaultMenu = [NSApp mainMenu];
    addProfilerItem(gDefaultMenu.itemArray.firstObject.submenu);
}

}
