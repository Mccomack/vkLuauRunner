require("./demo")

local first = Window.new("vkLuauRunner", 800, 600)
local second = Window.new("Second window", 480, 320)
second.X = first.X + first.Width + 20
second.Y = first.Y

local secondOpen = true

second.Resized:Connect(function(w, h)
    print(`second resized: {w}x{h}`)
end)

first.KeyDown:Connect(function(key, isRepeat)
    if key == "Escape" and not isRepeat then
        first:Close()
    end
end)

first:SetMenu({
    { Title = "File", Items = {
        { Id = "new", Title = "New Window", Shortcut = "CmdOrCtrl+N" },
        { Separator = true },
        { Id = "close", Title = "Close", Shortcut = "CmdOrCtrl+W" },
    }},
    { Title = "View", Items = {
        { Id = "grid", Title = "Show Grid", Check = true, Checked = true },
    }},
})

first.MenuClicked:Connect(function(id, checked)
    if id == "close" then
        first:Close()
    else
        print(`menu: {id} {checked}`)
    end
end)

first.MouseDown:Connect(function(button, x, y)
    print(`{button} click at {x}, {y}`)
end)

second.Closed:Connect(function()
    secondOpen = false
    print("second closed")
end)

first.Closed:Connect(function()
    print("first closed")
    if secondOpen then
        second:Close()
    end
end)

task.delay(10, function()
    if secondOpen then
        second:Close()
    end
end)
