export type stringable = string | number | {[any]: any} | boolean | nil

-- Enum (docs/luau.md#enum). Enum.WindowMode 항목의 타입은 EnumWindowMode
declare extern type EnumItem with
    Name: string
    Value: number
    EnumType: Enum
end

declare extern type Enum with
end

declare extern type EnumKey extends EnumItem with
end

declare extern type EnumKey_INTERNAL extends Enum with
    Unknown: EnumKey
    Space: EnumKey
    Apostrophe: EnumKey
    Comma: EnumKey
    Minus: EnumKey
    Period: EnumKey
    Slash: EnumKey
    Num0: EnumKey
    Num1: EnumKey
    Num2: EnumKey
    Num3: EnumKey
    Num4: EnumKey
    Num5: EnumKey
    Num6: EnumKey
    Num7: EnumKey
    Num8: EnumKey
    Num9: EnumKey
    Semicolon: EnumKey
    Equal: EnumKey
    A: EnumKey
    B: EnumKey
    C: EnumKey
    D: EnumKey
    E: EnumKey
    F: EnumKey
    G: EnumKey
    H: EnumKey
    I: EnumKey
    J: EnumKey
    K: EnumKey
    L: EnumKey
    M: EnumKey
    N: EnumKey
    O: EnumKey
    P: EnumKey
    Q: EnumKey
    R: EnumKey
    S: EnumKey
    T: EnumKey
    U: EnumKey
    V: EnumKey
    W: EnumKey
    X: EnumKey
    Y: EnumKey
    Z: EnumKey
    LeftBracket: EnumKey
    Backslash: EnumKey
    RightBracket: EnumKey
    GraveAccent: EnumKey
    Escape: EnumKey
    Enter: EnumKey
    Tab: EnumKey
    Backspace: EnumKey
    Insert: EnumKey
    Delete: EnumKey
    ArrowRight: EnumKey
    ArrowLeft: EnumKey
    ArrowDown: EnumKey
    ArrowUp: EnumKey
    PageUp: EnumKey
    PageDown: EnumKey
    Home: EnumKey
    End: EnumKey
    CapsLock: EnumKey
    ScrollLock: EnumKey
    NumLock: EnumKey
    PrintScreen: EnumKey
    Pause: EnumKey
    F1: EnumKey
    F2: EnumKey
    F3: EnumKey
    F4: EnumKey
    F5: EnumKey
    F6: EnumKey
    F7: EnumKey
    F8: EnumKey
    F9: EnumKey
    F10: EnumKey
    F11: EnumKey
    F12: EnumKey
    NumPad0: EnumKey
    NumPad1: EnumKey
    NumPad2: EnumKey
    NumPad3: EnumKey
    NumPad4: EnumKey
    NumPad5: EnumKey
    NumPad6: EnumKey
    NumPad7: EnumKey
    NumPad8: EnumKey
    NumPad9: EnumKey
    NumPadDecimal: EnumKey
    NumPadDivide: EnumKey
    NumPadMultiply: EnumKey
    NumPadSubtract: EnumKey
    NumPadAdd: EnumKey
    NumPadEnter: EnumKey
    NumPadEqual: EnumKey
    LeftShift: EnumKey
    LeftControl: EnumKey
    LeftAlt: EnumKey
    LeftSuper: EnumKey
    RightShift: EnumKey
    RightControl: EnumKey
    RightAlt: EnumKey
    RightSuper: EnumKey
    Menu: EnumKey
    function GetEnumItems(self): { EnumKey }
end

declare extern type EnumMouseButton extends EnumItem with
end

declare extern type EnumMouseButton_INTERNAL extends Enum with
    Left: EnumMouseButton
    Middle: EnumMouseButton
    Right: EnumMouseButton
    X1: EnumMouseButton
    X2: EnumMouseButton
    function GetEnumItems(self): { EnumMouseButton }
end

declare extern type EnumWindowMode extends EnumItem with
end

declare extern type EnumWindowMode_INTERNAL extends Enum with
    Windowed: EnumWindowMode
    Fullscreen: EnumWindowMode
    Borderless: EnumWindowMode
    function GetEnumItems(self): { EnumWindowMode }
end

declare extern type EnumMenuBarKind extends EnumItem with
end

declare extern type EnumMenuBarKind_INTERNAL extends Enum with
    Native: EnumMenuBarKind
    Virtual: EnumMenuBarKind
    None: EnumMenuBarKind
    function GetEnumItems(self): { EnumMenuBarKind }
end

declare extern type EnumTheme extends EnumItem with
end

declare extern type EnumTheme_INTERNAL extends Enum with
    Light: EnumTheme
    Dark: EnumTheme
    Unknown: EnumTheme
    function GetEnumItems(self): { EnumTheme }
end

declare extern type EnumOS extends EnumItem with
end

declare extern type EnumOS_INTERNAL extends Enum with
    Windows: EnumOS
    macOS: EnumOS
    Linux: EnumOS
    Unknown: EnumOS
    function GetEnumItems(self): { EnumOS }
end

declare extern type EnumPowerState extends EnumItem with
end

declare extern type EnumPowerState_INTERNAL extends Enum with
    OnBattery: EnumPowerState
    NoBattery: EnumPowerState
    Charging: EnumPowerState
    Charged: EnumPowerState
    Unknown: EnumPowerState
    function GetEnumItems(self): { EnumPowerState }
end

declare extern type EnumGamepadButton extends EnumItem with
end

declare extern type EnumGamepadButton_INTERNAL extends Enum with
    South: EnumGamepadButton
    East: EnumGamepadButton
    West: EnumGamepadButton
    North: EnumGamepadButton
    Back: EnumGamepadButton
    Guide: EnumGamepadButton
    Start: EnumGamepadButton
    LeftStick: EnumGamepadButton
    RightStick: EnumGamepadButton
    LeftShoulder: EnumGamepadButton
    RightShoulder: EnumGamepadButton
    DPadUp: EnumGamepadButton
    DPadDown: EnumGamepadButton
    DPadLeft: EnumGamepadButton
    DPadRight: EnumGamepadButton
    Misc1: EnumGamepadButton
    RightPaddle1: EnumGamepadButton
    LeftPaddle1: EnumGamepadButton
    RightPaddle2: EnumGamepadButton
    LeftPaddle2: EnumGamepadButton
    Touchpad: EnumGamepadButton
    Misc2: EnumGamepadButton
    Misc3: EnumGamepadButton
    Misc4: EnumGamepadButton
    Misc5: EnumGamepadButton
    Misc6: EnumGamepadButton
    function GetEnumItems(self): { EnumGamepadButton }
end

declare extern type EnumGamepadAxis extends EnumItem with
end

declare extern type EnumGamepadAxis_INTERNAL extends Enum with
    LeftX: EnumGamepadAxis
    LeftY: EnumGamepadAxis
    RightX: EnumGamepadAxis
    RightY: EnumGamepadAxis
    LeftTrigger: EnumGamepadAxis
    RightTrigger: EnumGamepadAxis
    function GetEnumItems(self): { EnumGamepadAxis }
end

declare extern type EnumGamepadType extends EnumItem with
end

declare extern type EnumGamepadType_INTERNAL extends Enum with
    Standard: EnumGamepadType
    Xbox360: EnumGamepadType
    XboxOne: EnumGamepadType
    PS3: EnumGamepadType
    PS4: EnumGamepadType
    PS5: EnumGamepadType
    SwitchPro: EnumGamepadType
    JoyConLeft: EnumGamepadType
    JoyConRight: EnumGamepadType
    JoyConPair: EnumGamepadType
    GameCube: EnumGamepadType
    Steam: EnumGamepadType
    Unknown: EnumGamepadType
    function GetEnumItems(self): { EnumGamepadType }
end

declare extern type EnumTextXAlignment extends EnumItem with
end

declare extern type EnumTextXAlignment_INTERNAL extends Enum with
    Left: EnumTextXAlignment
    Center: EnumTextXAlignment
    Right: EnumTextXAlignment
    function GetEnumItems(self): { EnumTextXAlignment }
end

declare extern type EnumTextYAlignment extends EnumItem with
end

declare extern type EnumTextYAlignment_INTERNAL extends Enum with
    Top: EnumTextYAlignment
    Center: EnumTextYAlignment
    Bottom: EnumTextYAlignment
    function GetEnumItems(self): { EnumTextYAlignment }
end

declare extern type EnumFillDirection extends EnumItem with
end

declare extern type EnumFillDirection_INTERNAL extends Enum with
    Horizontal: EnumFillDirection
    Vertical: EnumFillDirection
    function GetEnumItems(self): { EnumFillDirection }
end

declare extern type EnumSortOrder extends EnumItem with
end

declare extern type EnumSortOrder_INTERNAL extends Enum with
    LayoutOrder: EnumSortOrder
    Custom: EnumSortOrder
    function GetEnumItems(self): { EnumSortOrder }
end

declare extern type EnumMessageKind extends EnumItem with
end

declare extern type EnumMessageKind_INTERNAL extends Enum with
    Info: EnumMessageKind
    Warning: EnumMessageKind
    Error: EnumMessageKind
    function GetEnumItems(self): { EnumMessageKind }
end

declare extern type EnumFsError extends EnumItem with
end

declare extern type EnumFsError_INTERNAL extends Enum with
    NotFound: EnumFsError
    Exists: EnumFsError
    NotAFile: EnumFsError
    NotADirectory: EnumFsError
    NotEmpty: EnumFsError
    TooLarge: EnumFsError
    NoSpace: EnumFsError
    Denied: EnumFsError
    Io: EnumFsError
    function GetEnumItems(self): { EnumFsError }
end

declare extern type EnumFsKind extends EnumItem with
end

declare extern type EnumFsKind_INTERNAL extends Enum with
    File: EnumFsKind
    Directory: EnumFsKind
    Other: EnumFsKind
    function GetEnumItems(self): { EnumFsKind }
end

declare extern type Enums with
    Key: EnumKey_INTERNAL
    MouseButton: EnumMouseButton_INTERNAL
    WindowMode: EnumWindowMode_INTERNAL
    MenuBarKind: EnumMenuBarKind_INTERNAL
    Theme: EnumTheme_INTERNAL
    OS: EnumOS_INTERNAL
    PowerState: EnumPowerState_INTERNAL
    GamepadButton: EnumGamepadButton_INTERNAL
    GamepadAxis: EnumGamepadAxis_INTERNAL
    GamepadType: EnumGamepadType_INTERNAL
    TextXAlignment: EnumTextXAlignment_INTERNAL
    TextYAlignment: EnumTextYAlignment_INTERNAL
    FillDirection: EnumFillDirection_INTERNAL
    SortOrder: EnumSortOrder_INTERNAL
    MessageKind: EnumMessageKind_INTERNAL
    FsError: EnumFsError_INTERNAL
    FsKind: EnumFsKind_INTERNAL
end

declare Enum: Enums

declare function add(v1: number, v2: number): number
declare function security(): string
export type Permission =
    "net"
    | "listen"
    | "process"
    | "env"
    | "shortcut"
    | "window"
    | "clipboard"
    | "notification"
    | "dialog"
    | "tray"
    | "input"
    | "worker"
    | "ipc"
    | "instance"
    | "engine"
    | "require"
    | "storage"
    | "fs-read"
    | "fs-write"
    | "audio"
declare function hasPermission(name: Permission): boolean
declare function warn(...: any): ()
declare function printError(...: any): ()
declare function require(path: string): any

-- breakpoint: 프로파일러가 허용된 빌드에서만 이번 프레임 끝에 앱 정지
declare debug: {
    info: ((thread: thread, level: number, options: string) -> ...any)
        & ((level: number, options: string) -> ...any)
        & ((func: (...any) -> ...any, options: string) -> ...any),
    traceback: ((message: string?, level: number?) -> string)
        & ((thread: thread, message: string?, level: number?) -> string),
    breakpoint: () -> (),
}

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
    OS: EnumOS,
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


type Display = {
    Id: number,
    Name: string,
    Position: Vector2,
    Size: Vector2,
    UsablePosition: Vector2,
    UsableSize: Vector2,
    RefreshRate: number,
    Scale: number,
    Primary: boolean,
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
    function IsDescendantOf(self, ancestor: Instance): boolean

    ChildAdded: Event<Instance>
    ChildRemoved: Event<Instance>
    Destroying: Event<>
    Changed: Event<string>
end

declare extern type Window extends Instance with
    Title: string
    Size: Vector2
    Position: Vector2
    Resizable: boolean
    Mode: EnumWindowMode
    Visible: boolean
    FpsLimit: number
    VSync: boolean
    Fps: number

    PixelWidth: number
    PixelHeight: number
    Minimized: boolean
    Focused: boolean

    function Maximize(self): ()
    function Restore(self): ()
    function Minimize(self): ()
    function Focus(self): ()
    function Close(self, force: boolean?): ()
    function BindOnClose(self, handler: (() -> boolean?)?): ()

    OnPreRender: Event<number>
    OnRender: Event<number>
    Resized: Event<number, number>
    Moved: Event<number, number>
    FocusChanged: Event<boolean>
    Closed: Event<>

    MouseX: number
    MouseY: number
    MouseInside: boolean
    MenuBarHeight: number
    MenuBarKind: EnumMenuBarKind
    TextInputEnabled: boolean
    RelativeMouse: boolean
    CursorVisible: boolean

    IsClosed: boolean
    Maximized: boolean
    PixelDensity: number
    DisplayId: number
    AlwaysOnTop: boolean
    Opacity: number
    MinSize: Vector2

    function SetMenu(self, menu: { MenuItem }?): ()
    function SetMenuItem(self, id: string, props: { Title: string?, Enabled: boolean?, Checked: boolean? }): ()

    function GetMenuItem(self, id: string): { Title: string, Enabled: boolean, Check: boolean, Checked: boolean, Shortcut: string, Radio: boolean, Group: string? }?
    function ShowContextMenu(self, items: { MenuItem }, position: Vector2?): ()

    function IsKeyDown(self, key: EnumKey): boolean
    function IsMouseDown(self, button: EnumMouseButton): boolean
    function GetTouches(self): { Touch }

    KeyDown: Event<EnumKey, boolean, string>
    KeyUp: Event<EnumKey, string>
    FileDropped: Event<string, number, number>
    TextInput: Event<string>
    MouseMoved: Event<number, number, number, number>
    MouseDown: Event<EnumMouseButton, number, number>
    MouseUp: Event<EnumMouseButton, number, number>
    MouseWheel: Event<number, number>
    MouseEntered: Event<>
    MouseLeft: Event<>
    MenuClicked: Event<string, boolean>
    TouchDown: Event<number, number, number, number>
    TouchMoved: Event<number, number, number, number, number, number>
    TouchUp: Event<number, number, number>
    PenDown: Event<number, number, number, boolean>
    PenMoved: Event<number, number, number, number, number>
    PenUp: Event<number, number>
    ContextMenuClicked: Event<string, boolean>
    ContextMenuClosed: Event<>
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
    Interactable: boolean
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
    TextXAlignment: EnumTextXAlignment
    TextYAlignment: EnumTextYAlignment
    TextWrapped: boolean
end

declare extern type TextButton extends GuiObject with
    Text: string
    TextColor3: Color3
    TextTransparency: number
    TextSize: number
    TextXAlignment: EnumTextXAlignment
    TextYAlignment: EnumTextYAlignment
    TextWrapped: boolean
    AutoButtonColor: boolean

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
    AutoButtonColor: boolean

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
    FillDirection: EnumFillDirection
    Padding: UDim
    HorizontalAlignment: EnumTextXAlignment
    VerticalAlignment: EnumTextYAlignment
    SortOrder: EnumSortOrder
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

type WindowProps = {
    Name: string?,
    Title: string?,
    Size: Vector2?,
    Position: Vector2?,
    Resizable: boolean?,
    Mode: EnumWindowMode?,
    Visible: boolean?,
    FpsLimit: number?,
    VSync: boolean?,
    TextInputEnabled: boolean?,
    RelativeMouse: boolean?,
    CursorVisible: boolean?,
    AlwaysOnTop: boolean?,
    Opacity: number?,
    MinSize: Vector2?,
}

type ScreenGuiProps = {
    Name: string?,
    Parent: Window?,
    Enabled: boolean?,
    DisplayOrder: number?,
    IgnoreGuiInset: boolean?,
}

type FrameProps = {
    Name: string?,
    Parent: any,
    Position: UDim2?,
    Size: UDim2?,
    AnchorPoint: Vector2?,
    BackgroundColor3: Color3?,
    BackgroundTransparency: number?,
    Visible: boolean?,
    Active: boolean?,
    Interactable: boolean?,
    ZIndex: number?,
    LayoutOrder: number?,
    ClipsDescendants: boolean?,
}

type TextLabelProps = {
    Name: string?,
    Parent: any,
    Position: UDim2?,
    Size: UDim2?,
    AnchorPoint: Vector2?,
    BackgroundColor3: Color3?,
    BackgroundTransparency: number?,
    Visible: boolean?,
    Active: boolean?,
    Interactable: boolean?,
    ZIndex: number?,
    LayoutOrder: number?,
    ClipsDescendants: boolean?,
    Text: string?,
    TextColor3: Color3?,
    TextTransparency: number?,
    TextSize: number?,
    TextXAlignment: EnumTextXAlignment?,
    TextYAlignment: EnumTextYAlignment?,
    TextWrapped: boolean?,
}

type TextButtonProps = {
    Name: string?,
    Parent: any,
    Position: UDim2?,
    Size: UDim2?,
    AnchorPoint: Vector2?,
    BackgroundColor3: Color3?,
    BackgroundTransparency: number?,
    Visible: boolean?,
    Active: boolean?,
    Interactable: boolean?,
    ZIndex: number?,
    LayoutOrder: number?,
    ClipsDescendants: boolean?,
    Text: string?,
    TextColor3: Color3?,
    TextTransparency: number?,
    TextSize: number?,
    TextXAlignment: EnumTextXAlignment?,
    TextYAlignment: EnumTextYAlignment?,
    TextWrapped: boolean?,
    AutoButtonColor: boolean?,
}

type ImageLabelProps = {
    Name: string?,
    Parent: any,
    Position: UDim2?,
    Size: UDim2?,
    AnchorPoint: Vector2?,
    BackgroundColor3: Color3?,
    BackgroundTransparency: number?,
    Visible: boolean?,
    Active: boolean?,
    Interactable: boolean?,
    ZIndex: number?,
    LayoutOrder: number?,
    ClipsDescendants: boolean?,
    Image: string?,
    ImageColor3: Color3?,
    ImageTransparency: number?,
}

type ImageButtonProps = {
    Name: string?,
    Parent: any,
    Position: UDim2?,
    Size: UDim2?,
    AnchorPoint: Vector2?,
    BackgroundColor3: Color3?,
    BackgroundTransparency: number?,
    Visible: boolean?,
    Active: boolean?,
    Interactable: boolean?,
    ZIndex: number?,
    LayoutOrder: number?,
    ClipsDescendants: boolean?,
    Image: string?,
    ImageColor3: Color3?,
    ImageTransparency: number?,
    AutoButtonColor: boolean?,
}

type UICornerProps = {
    Name: string?,
    Parent: any,
    CornerRadius: UDim?,
}

type UIListLayoutProps = {
    Name: string?,
    Parent: any,
    FillDirection: EnumFillDirection?,
    Padding: UDim?,
    HorizontalAlignment: EnumTextXAlignment?,
    VerticalAlignment: EnumTextYAlignment?,
    SortOrder: EnumSortOrder?,
}

type UIPaddingProps = {
    Name: string?,
    Parent: any,
    PaddingTop: UDim?,
    PaddingBottom: UDim?,
    PaddingLeft: UDim?,
    PaddingRight: UDim?,
}

type UIStrokeProps = {
    Name: string?,
    Parent: any,
    Color: Color3?,
    Thickness: number?,
    Transparency: number?,
    Enabled: boolean?,
}

declare Instance: {
    new: ((className: "Window", properties: WindowProps?) -> Window)
        & ((className: "ScreenGui", properties: ScreenGuiProps?) -> ScreenGui)
        & ((className: "Frame", properties: FrameProps?) -> Frame)
        & ((className: "TextLabel", properties: TextLabelProps?) -> TextLabel)
        & ((className: "TextButton", properties: TextButtonProps?) -> TextButton)
        & ((className: "ImageLabel", properties: ImageLabelProps?) -> ImageLabel)
        & ((className: "ImageButton", properties: ImageButtonProps?) -> ImageButton)
        & ((className: "UICorner", properties: UICornerProps?) -> UICorner)
        & ((className: "UIListLayout", properties: UIListLayoutProps?) -> UIListLayout)
        & ((className: "UIPadding", properties: UIPaddingProps?) -> UIPadding)
        & ((className: "UIStroke", properties: UIStrokeProps?) -> UIStroke),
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

-- Net (권한: net, listen). Async는 yield. 네트워크 실패는 nil, err
type NetBytes = string | buffer
type NetHeaders = { [string]: string }

export type FetchOptions = {
    Method: string?,
    Headers: NetHeaders?,
    Body: NetBytes?,
    Timeout: number?,
    MaxBytes: number?,
    MaxRedirects: number?,
}

export type FetchResponse = {
    Status: number,
    Headers: NetHeaders,
    Body: string,
    Url: string,
}

export type WebSocket = {
    Url: string,
    Open: boolean,
    Send: (self: WebSocket, data: NetBytes) -> boolean,
    Close: (self: WebSocket, code: number?, reason: string?) -> (),
    Message: Event<NetBytes>,
    Closed: Event<number, string>,
}

export type NetConnection = {
    RemoteHost: string,
    RemotePort: number,
    Open: boolean,
    Write: (self: NetConnection, data: NetBytes) -> boolean,
    Close: (self: NetConnection) -> (),
    Data: Event<string>,
    Closed: Event<string?>,
}

export type Listener = {
    Port: number,
    Close: (self: Listener) -> (),
    Connection: Event<NetConnection>,
}

export type UdpSocket = {
    Port: number,
    Send: (self: UdpSocket, data: NetBytes, host: string, port: number) -> boolean,
    Close: (self: UdpSocket) -> (),
    Message: Event<string, string, number>,
}

export type HttpRequest = {
    Method: string,
    Path: string,
    Query: { [string]: string },
    Headers: NetHeaders,
    Body: string,
    RemoteHost: string,
}

export type HttpReply = {
    Status: number?,
    Headers: NetHeaders?,
    Body: NetBytes?,
}

export type HttpServer = {
    Port: number,
    Close: (self: HttpServer) -> (),
}

export type ServeOptions = {
    Port: number,
    Host: string?,
    WebSocket: ((socket: WebSocket, request: HttpRequest) -> ())?,
}

declare Net: {
    FetchAsync: (url: string, options: FetchOptions?) -> (FetchResponse?, string?),
    WebSocketAsync: (url: string, options: { Headers: NetHeaders?, Timeout: number? }?) -> (WebSocket?, string?),
    ConnectAsync: (host: string, port: number, options: { Tls: boolean?, Timeout: number? }?) -> (NetConnection?, string?),
    Listen: (options: { Port: number, Host: string? }) -> (Listener?, string?),
    Udp: (options: { Port: number?, Host: string? }?) -> (UdpSocket?, string?),
    Serve: (options: ServeOptions, handler: (request: HttpRequest) -> HttpReply) -> (HttpServer?, string?),
}

-- Fs (권한: storage, fs-read, fs-write). Async는 yield. 실패는 nil 또는 false, 오류, 메시지
-- Fs는 절대 경로나 app:/, data:/ 경로. Fs.App, Fs.Data는 그 루트 기준 상대 경로
export type FsEntry = {
    Name: string,
    -- 링크는 Other
    Kind: EnumFsKind,
}

export type FsInfo = {
    Kind: EnumFsKind,
    Size: number,
    -- 유닉스 초
    Modified: number,
}

export type FsRoot = {
    ReadAsync: (self: FsRoot, path: string) -> (string?, EnumFsError?, string?),
    WriteAsync: (self: FsRoot, path: string, data: string | buffer) -> (boolean, EnumFsError?, string?),
    AppendAsync: (self: FsRoot, path: string, data: string | buffer) -> (boolean, EnumFsError?, string?),
    ListAsync: (self: FsRoot, path: string?) -> ({ FsEntry }?, EnumFsError?, string?),
    StatAsync: (self: FsRoot, path: string) -> (FsInfo?, EnumFsError?, string?),
    MakeDirAsync: (self: FsRoot, path: string) -> (boolean, EnumFsError?, string?),
    RenameAsync: (self: FsRoot, from: string, to: string) -> (boolean, EnumFsError?, string?),
    RemoveAsync: (self: FsRoot, path: string, options: { Recursive: boolean? }?) -> (boolean, EnumFsError?, string?),
    -- 예: Fs.Data:Path("a.md") == "data:/a.md"
    Path: (self: FsRoot, path: string) -> string,
}

declare Fs: {
    App: FsRoot,
    Data: FsRoot,
    -- fs-read
    HomePath: string,
    TempPath: string,

    ReadAsync: (self: any, path: string) -> (string?, EnumFsError?, string?),
    WriteAsync: (self: any, path: string, data: string | buffer) -> (boolean, EnumFsError?, string?),
    AppendAsync: (self: any, path: string, data: string | buffer) -> (boolean, EnumFsError?, string?),
    ListAsync: (self: any, path: string) -> ({ FsEntry }?, EnumFsError?, string?),
    StatAsync: (self: any, path: string) -> (FsInfo?, EnumFsError?, string?),
    MakeDirAsync: (self: any, path: string) -> (boolean, EnumFsError?, string?),
    RenameAsync: (self: any, from: string, to: string) -> (boolean, EnumFsError?, string?),
    RemoveAsync: (self: any, path: string, options: { Recursive: boolean? }?) -> (boolean, EnumFsError?, string?),
}

-- 문자열만 다룸. 출력 구분자는 '/'
declare Path: {
    -- 첫 조각이 기준. 뒤의 절대, 접두어 조각과 기준 루트 위로 가는 ..는 오류
    Join: (...string) -> string,
    Parent: (path: string) -> string,
    Name: (path: string) -> string,
    -- 예: ".luau". 없으면 ""
    Extension: (path: string) -> string,
    IsAbsolute: (path: string) -> boolean,
    -- 상대 경로만 Process.Cwd 기준 절대 경로로
    Resolve: (path: string) -> string,
}

export type IpcValue = nil | boolean | number | string | buffer | vector | { [string | number]: IpcValue }

export type Channel = {
    Name: string,
    Send: (self: Channel, value: IpcValue) -> (),
    Message: Event<IpcValue>,
}

declare Ipc: {
    Channel: (name: string) -> Channel,
}

-- Worker: 스크립트마다 별도 스레드와 State. 값은 복사로만 오감
export type WorkerValue = nil | boolean | number | string | buffer | vector | { [string | number]: WorkerValue }

export type WorkerHandle = {
    Name: string,
    Path: string,
    Running: boolean,

    -- 끝난 워커면 false
    Send: (self: WorkerHandle, value: WorkerValue) -> boolean,
    Terminate: (self: WorkerHandle) -> (),

    OnMessage: Event<WorkerValue>,
    OnError: Event<string, string>,
    -- 0 정상, 1 오류, 2 Terminate
    OnExit: Event<number>,
}

export type WorkerOptions = {
    -- 호출자 능력과의 교집합. 없으면 호출자 능력 그대로
    Permissions: { Permission }?,
}

declare Worker: {
    new: (path: string, options: WorkerOptions?) -> WorkerHandle,
}

-- 워커 안에서만 값이 있음
declare Parent: {
    Send: (self: any, value: WorkerValue) -> (),
    Close: (self: any) -> (),
    OnMessage: Event<WorkerValue>,
}

-- 게임패드, 터치
type Touch = {
    Id: number,
    X: number,
    Y: number,
    Pressure: number,
}

type GamepadInfo = {
    Id: number,
    Name: string,
    Type: EnumGamepadType,
}

export type Gamepad = {
    Deadzone: number,

    GetConnected: (self: any) -> { GamepadInfo },
    IsButtonDown: (self: any, id: number, button: EnumGamepadButton) -> boolean,
    GetAxis: (self: any, id: number, axis: EnumGamepadAxis) -> number,
    GetRawAxis: (self: any, id: number, axis: EnumGamepadAxis) -> number,
    Rumble: (self: any, id: number, low: number, high: number, ms: number) -> boolean,

    Connected: Event<number, string>,
    Disconnected: Event<number>,
    ButtonDown: Event<number, EnumGamepadButton>,
    ButtonUp: Event<number, EnumGamepadButton>,
    AxisMoved: Event<number, EnumGamepadAxis, number>,
}

-- 클립보드 확장, 전역 단축키, 전원 정보 (docs/system.md)

type ClipboardImage = {
    Width: number,
    Height: number,
    Pixels: string,
}

export type Clipboard = {
    HasText: (self: any) -> boolean,
    GetText: (self: any) -> string,
    SetText: (self: any, text: string) -> (),
    Clear: (self: any) -> (),
    GetImage: (self: any) -> ClipboardImage?,
    SetImage: (self: any, width: number, height: number, pixels: string) -> (),
    GetFormats: (self: any) -> { string },

    Changed: Event<>,
}

export type GlobalShortcut = {
    Supported: boolean,

    Register: (self: any, accelerator: string) -> boolean,
    Unregister: (self: any, accelerator: string) -> (),
    UnregisterAll: (self: any) -> (),
    IsRegistered: (self: any, accelerator: string) -> boolean,

    Triggered: Event<string>,
}

export type Power = {
    State: EnumPowerState,
    Percent: number,
    SecondsLeft: number,
    OnBattery: boolean,

    GetInfo: (self: any) -> { State: EnumPowerState, Percent: number?, SecondsLeft: number?, OnBattery: boolean },

    Changed: Event<EnumPowerState, number>,
    Suspend: Event<>,
    Resume: Event<>,
}

-- 알림과 트레이

export type NotificationOptions = {
    Subtitle: string?,
    Silent: boolean?,
}

export type Notification = {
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

export type TrayService = {
    Create: (self: any, iconPath: string?, tooltip: string?) -> Tray,
}

-- 서비스 (docs/luau.md#engine과-서비스)

export type Log = {
    Debug: (self: any, ...any) -> (),
    Info: (self: any, ...any) -> (),
    Warn: (self: any, ...any) -> (),
    Error: (self: any, ...any) -> (),
}

export type FileDialogFilter = {
    Name: string,
    Pattern: string,
}

export type OpenFileOptions = {
    Title: string?,
    DefaultPath: string?,
    Filters: { FileDialogFilter }?,
    AllowMultiple: boolean?,
}

export type FileDialogOptions = {
    Title: string?,
    DefaultPath: string?,
    Filters: { FileDialogFilter }?,
}

export type MessageOptions = {
    Title: string?,
    Message: string?,
    Kind: EnumMessageKind?,
    Buttons: { string }?,
    DefaultButton: number?,
}

-- 콜백을 주면 yield하지 않고 결과를 콜백으로 (docs/luau.md#대화상자)
export type Dialog = {
    ShowOpenFileAsync: ((self: any, parent: Window?, options: OpenFileOptions?) -> { string }?)
        & ((self: any, parent: Window?, options: OpenFileOptions?, callback: (paths: { string }?) -> ()) -> ())
        & ((self: any, parent: Window?, callback: (paths: { string }?) -> ()) -> ()),
    ShowSaveFileAsync: ((self: any, parent: Window?, options: FileDialogOptions?) -> string?)
        & ((self: any, parent: Window?, options: FileDialogOptions?, callback: (path: string?) -> ()) -> ())
        & ((self: any, parent: Window?, callback: (path: string?) -> ()) -> ()),
    ShowFolderAsync: ((self: any, parent: Window?, options: FileDialogOptions?) -> string?)
        & ((self: any, parent: Window?, options: FileDialogOptions?, callback: (path: string?) -> ()) -> ())
        & ((self: any, parent: Window?, callback: (path: string?) -> ()) -> ()),
    ShowMessageAsync: ((self: any, parent: Window?, options: MessageOptions?) -> (number, string))
        & ((self: any, parent: Window?, options: MessageOptions?, callback: (button: number, label: string) -> ()) -> ())
        & ((self: any, parent: Window?, callback: (button: number, label: string) -> ()) -> ()),
}

-- 소리 재생 (권한: audio). 형식은 WAV, FLAC, MP3, OGG Vorbis, 모노나 스테레오
-- 위치(Position)는 모노 소리에만 적용. 리스너가 기본 원점이 아니면 SetListener

export type SoundId = number
export type VoiceId = number

export type SoundInfo = {
    Duration: number,
    Channels: number,
    SampleRate: number,
}

export type LoadOptions = {
    -- 디코딩한 PCM 크기 상한(바이트). 기본 256MB, 최대 2147483647
    MaxBytes: number?,
}

export type PlayOptions = {
    Volume: number?,
    Speed: number?,
    Loop: boolean?,
    -- 거리 감쇠까지 거친 최종 gain의 하한과 상한. 기본은 0과 1: 1 넘게 키우려면 MaxGain을 올림
    MinGain: number?,
    MaxGain: number?,
    Position: vector?,
}

export type VoiceOptions = {
    Volume: number?,
    Speed: number?,
    Loop: boolean?,
    MinGain: number?,
    MaxGain: number?,
    Position: (vector | false)?,
}

export type Audio = {
    MasterVolume: number,
    Available: boolean,

    Load: (self: any, data: string | buffer, options: LoadOptions?) -> (SoundId?, string?),
    Unload: (self: any, sound: SoundId) -> boolean,
    GetSoundInfo: (self: any, sound: SoundId) -> SoundInfo?,
    Play: (self: any, sound: SoundId, options: PlayOptions?) -> (VoiceId?, string?),
    Stop: (self: any, voice: VoiceId) -> boolean,
    Pause: (self: any, voice: VoiceId) -> boolean,
    Resume: (self: any, voice: VoiceId) -> boolean,
    IsPlaying: (self: any, voice: VoiceId) -> boolean,
    SetVoice: (self: any, voice: VoiceId, options: VoiceOptions) -> boolean,
    SetListener: (self: any, position: vector, forward: vector?, up: vector?) -> (),

    Ended: Event<VoiceId>,
}

export type Engine = {
    GetService: ((self: any, name: "Clipboard") -> Clipboard)
        & ((self: any, name: "Power") -> Power)
        & ((self: any, name: "GlobalShortcut") -> GlobalShortcut)
        & ((self: any, name: "Gamepad") -> Gamepad)
        & ((self: any, name: "Notification") -> Notification)
        & ((self: any, name: "Log") -> Log)
        & ((self: any, name: "Dialog") -> Dialog)
        & ((self: any, name: "Tray") -> TrayService)
        & ((self: any, name: "Audio") -> Audio),

    Name: string,
    Version: string,
    GitHash: string,
    IsDebug: boolean,
    DataPath: string,
    Theme: EnumTheme,
    Clipboard: string,
    DeltaTime: number,

    Quit: (self: any) -> (),
    GetDisplays: (self: any) -> { Display },
    GetArgs: (self: any) -> { string },

    Frame: Event<number>,
    ThemeChanged: Event<EnumTheme>,

    SetAboutMenuItem: (self: any, title: string?) -> boolean,
    AboutMenuClicked: Event<>,
}

declare engine: Engine
