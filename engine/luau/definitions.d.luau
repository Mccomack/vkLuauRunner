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

declare Window: {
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
}
