export type stringable = string | number | {[any]: any} | boolean | nil

declare engine: {
    smth: () -> (),
}

declare extern type Enum with
    member: string
    function something(self): number
end

declare Enum: Enum

declare function add(v1: number, v2: number): number
declare function security(): string
declare function printSecurityLevel(): nil
declare function getSecurityLevel(): number
export type Permission = "process" | "env" | "shortcut"
declare function hasPermission(name: Permission): boolean
declare function warn(...: any): ()
declare function printError(...: any): ()
declare function require(path: string): any

-- declare class test
--     function somemethod(): string
--     function toMoneyFace(str: string): string
-- end

-- declare test: test
declare test: {
    somemethod: () -> string;
    toMoneyFace: (str: stringable) -> string;
}

declare Platform: {
    OS: "Windows" | "macOS" | "Linux" | "Unknown",
}

declare task: {
    spawn: <T...>(f: ((T...) -> ()) | thread, T...) -> thread;
    defer: <T...>(f: ((T...) -> ()) | thread, T...) -> thread;
    delay: <T...>(seconds: number, f: ((T...) -> ()) | thread, T...) -> thread;
    cancel: (thread: thread) -> ();
    wait: (seconds: number?) -> number;
}

export type Connection = {
    Connected: boolean,
    Disconnect: (self: Connection) -> (),
}

export type Event<T...> = {
    Connect: (self: Event<T...>, handler: (T...) -> ()) -> Connection,
    Once: (self: Event<T...>, handler: (T...) -> ()) -> Connection,
    Wait: (self: Event<T...>) -> T...,
}

export type Key = "Unknown" | "Space" | "Apostrophe" | "Comma" | "Minus" | "Period" | "Slash" | "Num0" | "Num1" | "Num2" | "Num3" | "Num4" | "Num5" | "Num6" | "Num7" | "Num8" | "Num9" | "Semicolon" | "Equal" | "A" | "B" | "C" | "D" | "E" | "F" | "G" | "H" | "I" | "J" | "K" | "L" | "M" | "N" | "O" | "P" | "Q" | "R" | "S" | "T" | "U" | "V" | "W" | "X" | "Y" | "Z" | "LeftBracket" | "Backslash" | "RightBracket" | "GraveAccent" | "Escape" | "Enter" | "Tab" | "Backspace" | "Insert" | "Delete" | "ArrowRight" | "ArrowLeft" | "ArrowDown" | "ArrowUp" | "PageUp" | "PageDown" | "Home" | "End" | "CapsLock" | "ScrollLock" | "NumLock" | "PrintScreen" | "Pause" | "F1" | "F2" | "F3" | "F4" | "F5" | "F6" | "F7" | "F8" | "F9" | "F10" | "F11" | "F12" | "NumPad0" | "NumPad1" | "NumPad2" | "NumPad3" | "NumPad4" | "NumPad5" | "NumPad6" | "NumPad7" | "NumPad8" | "NumPad9" | "NumPadDecimal" | "NumPadDivide" | "NumPadMultiply" | "NumPadSubtract" | "NumPadAdd" | "NumPadEnter" | "NumPadEqual" | "LeftShift" | "LeftControl" | "LeftAlt" | "LeftSuper" | "RightShift" | "RightControl" | "RightAlt" | "RightSuper" | "Menu"

export type MouseButton = "Left" | "Middle" | "Right" | "X1" | "X2"

export type MenuItem = {
    Id: string?,
    Title: string?,
    Shortcut: string?,
    Enabled: boolean?,
    Checked: boolean?,
    Check: boolean?,
    Separator: boolean?,
    Items: { MenuItem }?,
    Radio: boolean?,
    Group: string?,
}

export type Window = {
    Title: string,
    Width: number,
    Height: number,
    X: number,
    Y: number,
    Resizable: boolean,
    Mode: "Windowed" | "Fullscreen" | "Borderless",
    Visible: boolean,
    FpsLimit: number,

    PixelWidth: number,
    PixelHeight: number,
    Minimized: boolean,
    Focused: boolean,

    Maximize: (self: any) -> (),
    Restore: (self: any) -> (),
    Minimize: (self: any) -> (),
    Focus: (self: any) -> (),
    Close: (self: any, force: boolean?) -> (),
    BindOnClose: (self: any, handler: (() -> boolean?)?) -> (),

    Resized: Event<number, number>,
    Moved: Event<number, number>,
    FocusChanged: Event<boolean>,
    Closed: Event<>,

    MouseX: number,
    MouseY: number,
    MouseInside: boolean,
    MenuBarHeight: number,
    MenuBarKind: "Native" | "Virtual" | "None",
    TextInputEnabled: boolean,
    RelativeMouse: boolean,
    CursorVisible: boolean,

    IsClosed: boolean,
    Maximized: boolean,
    PixelDensity: number,
    DisplayId: number,
    AlwaysOnTop: boolean,
    Opacity: number,
    MinWidth: number,
    MinHeight: number,

    SetMenu: (self: any, menu: { MenuItem }?) -> (),
    SetMenuItem: (self: any, id: string, props: { Title: string?, Enabled: boolean?, Checked: boolean? }) -> (),

    GetMenuItem: (self: any, id: string) -> { Title: string, Enabled: boolean, Check: boolean, Checked: boolean, Shortcut: string, Radio: boolean, Group: string? }?,
    ShowContextMenu: (self: any, items: { MenuItem }, x: number?, y: number?) -> (),

    IsKeyDown: (self: any, key: Key) -> boolean,
    IsMouseDown: (self: any, button: MouseButton) -> boolean,
    GetTouches: (self: any) -> { Touch },

    KeyDown: Event<Key, boolean, string>,
    KeyUp: Event<Key, string>,
    FileDropped: Event<string, number, number>,
    TextInput: Event<string>,
    MouseMoved: Event<number, number, number, number>,
    MouseDown: Event<MouseButton, number, number>,
    MouseUp: Event<MouseButton, number, number>,
    MouseWheel: Event<number, number>,
    MouseEntered: Event<>,
    MouseLeft: Event<>,
    MenuClicked: Event<string, boolean>,
    TouchDown: Event<number, number, number, number>,
    TouchMoved: Event<number, number, number, number, number, number>,
    TouchUp: Event<number, number, number>,
    PenDown: Event<number, number, number, boolean>,
    PenMoved: Event<number, number, number, number, number>,
    PenUp: Event<number, number>,
    ContextMenuClicked: Event<string, boolean>,
    ContextMenuClosed: Event<>,
}

type Display = {
    Id: number,
    Name: string,
    X: number,
    Y: number,
    Width: number,
    Height: number,
    UsableX: number,
    UsableY: number,
    UsableWidth: number,
    UsableHeight: number,
    RefreshRate: number,
    Scale: number,
    Primary: boolean,
}

declare App: {
    Name: string,
    Version: string,
    GitHash: string,
    IsDebug: boolean,
    DataPath: string,
    Theme: "Light" | "Dark" | "Unknown",
    Clipboard: string,
    Fps: number,
    DeltaTime: number,

    Quit: (self: any) -> (),
    GetDisplays: (self: any) -> { Display },
    GetArgs: (self: any) -> { string },

    Frame: Event<number>,
    ThemeChanged: Event<string>,

    SetAboutMenuItem: (self: any, title: string?) -> boolean,
    AboutMenuClicked: Event<>,
}

declare Window: {
    new: (title: string?, width: number?, height: number?) -> Window,
}

-- UI (docs/ui.md)
declare extern type UDim with
    Scale: number
    Offset: number
    function __add(self, other: UDim): UDim
    function __sub(self, other: UDim): UDim
end

declare extern type UDim2 with
    X: UDim
    Y: UDim
    Width: UDim
    Height: UDim
    function __add(self, other: UDim2): UDim2
    function __sub(self, other: UDim2): UDim2
end

declare extern type Vector2 with
    X: number
    Y: number
    Magnitude: number
    function __add(self, other: Vector2): Vector2
    function __sub(self, other: Vector2): Vector2
    function __mul(self, other: Vector2 | number): Vector2
    function __div(self, other: Vector2 | number): Vector2
    function __unm(self): Vector2
end

declare extern type Color3 with
    R: number
    G: number
    B: number
    function Lerp(self, goal: Color3, alpha: number): Color3
end

declare UDim: {
    new: (scale: number?, offset: number?) -> UDim,
}

declare UDim2: {
    new: ((xScale: number?, xOffset: number?, yScale: number?, yOffset: number?) -> UDim2)
        & ((x: UDim, y: UDim) -> UDim2),
    fromScale: (x: number?, y: number?) -> UDim2,
    fromOffset: (x: number?, y: number?) -> UDim2,
}

declare Vector2: {
    new: (x: number?, y: number?) -> Vector2,
}

declare Color3: {
    new: (r: number?, g: number?, b: number?) -> Color3,
    fromRGB: (r: number?, g: number?, b: number?) -> Color3,
    fromHSV: (h: number, s: number, v: number) -> Color3,
    fromHex: (hex: string) -> Color3,
}

export type TextXAlignment = "Left" | "Center" | "Right"
export type TextYAlignment = "Top" | "Center" | "Bottom"

declare extern type Instance with
    Name: string
    ClassName: string
    Parent: any

    function Destroy(self): ()
    function Clone(self): Instance
    function GetChildren(self): { Instance }
    function FindFirstChild(self, name: string, recursive: boolean?): Instance?
    function IsA(self, className: string): boolean
    function GetFullName(self): string
    function IsDescendantOf(self, ancestor: Instance | Window): boolean

    ChildAdded: Event<Instance>
    ChildRemoved: Event<Instance>
    Destroying: Event<>
    Changed: Event<string>
end

declare extern type ScreenGui extends Instance with
    Enabled: boolean
    DisplayOrder: number
    IgnoreGuiInset: boolean
end

declare extern type GuiObject extends Instance with
    Position: UDim2
    Size: UDim2
    AnchorPoint: Vector2
    BackgroundColor3: Color3
    BackgroundTransparency: number
    Visible: boolean
    Active: boolean
    ZIndex: number
    AbsolutePosition: Vector2
    AbsoluteSize: Vector2
    LayoutOrder: number
    ClipsDescendants: boolean
end

declare extern type Frame extends GuiObject with
end

declare extern type TextLabel extends GuiObject with
    Text: string
    TextColor3: Color3
    TextTransparency: number
    TextSize: number
    TextXAlignment: TextXAlignment
    TextYAlignment: TextYAlignment
    TextWrapped: boolean
end

declare extern type TextButton extends GuiObject with
    Text: string
    TextColor3: Color3
    TextTransparency: number
    TextSize: number
    TextXAlignment: TextXAlignment
    TextYAlignment: TextYAlignment
    TextWrapped: boolean

    MouseButton1Click: Event<>
    MouseButton1Down: Event<number, number>
    MouseButton1Up: Event<number, number>
    MouseEnter: Event<number, number>
    MouseLeave: Event<number, number>
    Activated: Event<>
end

-- Image는 콘텐츠 루트 기준 PNG 경로
declare extern type ImageLabel extends GuiObject with
    Image: string
    ImageColor3: Color3
    ImageTransparency: number
end

declare extern type ImageButton extends GuiObject with
    Image: string
    ImageColor3: Color3
    ImageTransparency: number

    MouseButton1Click: Event<>
    MouseButton1Down: Event<number, number>
    MouseButton1Up: Event<number, number>
    MouseEnter: Event<number, number>
    MouseLeave: Event<number, number>
    Activated: Event<>
end

declare extern type UICorner extends Instance with
    CornerRadius: UDim
end

declare extern type UIListLayout extends Instance with
    FillDirection: "Horizontal" | "Vertical"
    Padding: UDim
    HorizontalAlignment: TextXAlignment
    VerticalAlignment: TextYAlignment
    SortOrder: "LayoutOrder" | "Custom"
    AbsoluteContentSize: Vector2
end

declare extern type UIPadding extends Instance with
    PaddingTop: UDim
    PaddingBottom: UDim
    PaddingLeft: UDim
    PaddingRight: UDim
end

declare extern type UIStroke extends Instance with
    Color: Color3
    Thickness: number
    Transparency: number
    Enabled: boolean
end

-- 네이티브 대화상자 (docs/luau.md#대화상자)
export type FileDialogFilter = {
    Name: string,
    Pattern: string,
}

declare extern type FileDialog extends Instance with
    Title: string
    Mode: "Open" | "Save" | "Folder"
    AllowMultiple: boolean
    DefaultPath: string
    Filters: { FileDialogFilter }

    function Show(self): ()

    Selected: Event<{ string }>
    Canceled: Event<>
end

declare extern type MessageDialog extends Instance with
    Title: string
    Message: string
    Kind: "Info" | "Warning" | "Error"
    Buttons: { string }
    DefaultButton: number

    function Show(self): ()

    Result: Event<number, string>
end

declare Instance: {
    new: ((className: "ScreenGui", parent: Window?) -> ScreenGui)
        & ((className: "Frame", parent: Instance?) -> Frame)
        & ((className: "TextLabel", parent: Instance?) -> TextLabel)
        & ((className: "TextButton", parent: Instance?) -> TextButton)
        & ((className: "ImageLabel", parent: Instance?) -> ImageLabel)
        & ((className: "ImageButton", parent: Instance?) -> ImageButton)
        & ((className: "UICorner", parent: Instance?) -> UICorner)
        & ((className: "UIListLayout", parent: Instance?) -> UIListLayout)
        & ((className: "UIPadding", parent: Instance?) -> UIPadding)
        & ((className: "UIStroke", parent: Instance?) -> UIStroke)
        & ((className: "FileDialog", parent: Window?) -> FileDialog)
        & ((className: "MessageDialog", parent: Window?) -> MessageDialog),
}

-- Process와 Ipc
export type SpawnOptions = {
    Cwd: string?,
    Env: { [string]: string | false }?,
    Stdin: boolean?,
    MergeStderr: boolean?,
}

export type Child = {
    Pid: number,
    Running: boolean,
    ExitCode: number?,

    Write: (self: Child, data: string) -> boolean,
    CloseStdin: (self: Child) -> (),
    Kill: (self: Child, force: boolean?) -> boolean,

    Output: Event<string, boolean>,
    Exited: Event<number>,
}

declare Process: {
    Pid: number,
    Cwd: string,

    GetEnv: (name: string) -> string?,
    SetEnv: (name: string, value: string?) -> (),
    Spawn: (command: { string }, options: SpawnOptions?) -> Child,
}

export type IpcValue = nil | boolean | number | string | { [string | number]: IpcValue }

export type Channel = {
    Name: string,
    Send: (self: Channel, value: IpcValue) -> (),
    Message: Event<IpcValue>,
}

declare Ipc: {
    Channel: (name: string) -> Channel,
}

-- 게임패드, 터치
type Touch = {
    Id: number,
    X: number,
    Y: number,
    Pressure: number,
}

export type GamepadButton = "South" | "East" | "West" | "North" | "Back" | "Guide" | "Start"
    | "LeftStick" | "RightStick" | "LeftShoulder" | "RightShoulder"
    | "DPadUp" | "DPadDown" | "DPadLeft" | "DPadRight"
    | "Misc1" | "RightPaddle1" | "LeftPaddle1" | "RightPaddle2" | "LeftPaddle2" | "Touchpad"
    | "Misc2" | "Misc3" | "Misc4" | "Misc5" | "Misc6"
export type GamepadAxis = "LeftX" | "LeftY" | "RightX" | "RightY" | "LeftTrigger" | "RightTrigger"

type GamepadInfo = {
    Id: number,
    Name: string,
    Type: string,
}

declare Gamepad: {
    Deadzone: number,

    GetConnected: (self: any) -> { GamepadInfo },
    IsButtonDown: (self: any, id: number, button: GamepadButton) -> boolean,
    GetAxis: (self: any, id: number, axis: GamepadAxis) -> number,
    GetRawAxis: (self: any, id: number, axis: GamepadAxis) -> number,
    Rumble: (self: any, id: number, low: number, high: number, ms: number) -> boolean,

    Connected: Event<number, string>,
    Disconnected: Event<number>,
    ButtonDown: Event<number, GamepadButton>,
    ButtonUp: Event<number, GamepadButton>,
    AxisMoved: Event<number, GamepadAxis, number>,
}

-- 클립보드 확장, 전역 단축키, 전원 정보 (docs/system.md)

type ClipboardImage = {
    Width: number,
    Height: number,
    Pixels: string,
}

declare Clipboard: {
    HasText: (self: any) -> boolean,
    GetText: (self: any) -> string,
    SetText: (self: any, text: string) -> (),
    Clear: (self: any) -> (),
    GetImage: (self: any) -> ClipboardImage?,
    SetImage: (self: any, width: number, height: number, pixels: string) -> (),
    GetFormats: (self: any) -> { string },

    Changed: Event<>,
}

declare GlobalShortcut: {
    Supported: boolean,

    Register: (self: any, accelerator: string) -> boolean,
    Unregister: (self: any, accelerator: string) -> (),
    UnregisterAll: (self: any) -> (),
    IsRegistered: (self: any, accelerator: string) -> boolean,

    Triggered: Event<string>,
}

type PowerState = "OnBattery" | "NoBattery" | "Charging" | "Charged" | "Unknown"

declare Power: {
    State: PowerState,
    Percent: number,
    SecondsLeft: number,
    OnBattery: boolean,

    GetInfo: (self: any) -> { State: PowerState, Percent: number?, SecondsLeft: number?, OnBattery: boolean },

    Changed: Event<PowerState, number>,
    Suspend: Event<>,
    Resume: Event<>,
}

-- 알림과 트레이

export type NotificationOptions = {
    Subtitle: string?,
    Silent: boolean?,
}

declare Notification: {
    Supported: boolean,

    Show: (self: any, title: string, body: string?, options: NotificationOptions?) -> number,
    Close: (self: any, id: number) -> (),

    Clicked: Event<number>,
    Closed: Event<number>,
}

export type TrayMenuItem = {
    Id: string?,
    Title: string?,
    Enabled: boolean?,
    Checked: boolean?,
    Check: boolean?,
    Separator: boolean?,
    Items: { TrayMenuItem }?,
}

export type Tray = {
    Tooltip: string,
    IsDestroyed: boolean,

    SetMenu: (self: any, menu: { TrayMenuItem }?) -> (),
    SetMenuItem: (self: any, id: string, props: { Title: string?, Enabled: boolean?, Checked: boolean? }) -> (),
    Destroy: (self: any) -> (),

    Clicked: Event<>,
    MenuClicked: Event<string, boolean>,
}

declare Tray: {
    new: (iconPath: string?, tooltip: string?) -> Tray,
}
