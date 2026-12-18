require("./demo")

local first = Instance.new("Window", { Title = "vkLuauRunner", Size = Vector2.new(800, 600) })
local second = Instance.new("Window", { Title = "Second window", Size = Vector2.new(480, 320) })
second.Position = first.Position + Vector2.new(first.Size.X + 20, 0)

local secondOpen = true

second.Resized:Connect(function(w, h)
    print(`second resized: {w}x{h}`)
end)

first.KeyDown:Connect(function(key, isRepeat)
    if key == Enum.Key.Escape and not isRepeat then
        first:Close()
    end
end)

first:SetMenu({
    { Title = "File", Items = {
        { Id = "new", Title = "New Window", Shortcut = "CmdOrCtrl+N" },
        { Separator = true },
        { Id = "close", Title = "Close", Shortcut = "CmdOrCtrl+W" },
    }},
    { Title = "Dialog", Items = {
        { Id = "dlg-open", Title = "Open File..." },
        { Id = "dlg-open-multi", Title = "Open Files (Images)..." },
        { Id = "dlg-save", Title = "Save File..." },
        { Id = "dlg-folder", Title = "Choose Folder..." },
        { Separator = true },
        { Id = "dlg-info", Title = "Message (Info)" },
        { Id = "dlg-ask", Title = "Message (Save changes?)" },
        { Id = "dlg-error", Title = "Message (Error)" },
    }},
    { Title = "View", Items = {
        { Id = "grid", Title = "Show Grid", Check = true, Checked = true },
    }},
})

local Dialog = engine:GetService("Dialog")

local function printPaths(label, paths)
    if not paths then
        print(`{label} canceled`)
        return
    end
    print(`{label} selected {#paths}:`)
    for _, path in paths do
        print("  " .. path)
    end
end

local function printPath(label, path)
    print(if path then `{label} selected: {path}` else `{label} canceled`)
end

local dialogs = {
    ["dlg-open"] = function()
        printPaths("open", Dialog:ShowOpenFileAsync(first, { Title = "Open file" }))
    end,
    ["dlg-open-multi"] = function()
        printPaths("open", Dialog:ShowOpenFileAsync(first, {
            Title = "Open images",
            AllowMultiple = true,
            Filters = {
                { Name = "Images", Pattern = "png;jpg;jpeg" },
                { Name = "All files", Pattern = "*" },
            },
        }))
    end,
    ["dlg-save"] = function()
        printPath("save", Dialog:ShowSaveFileAsync(first, { Title = "Save file", DefaultPath = "untitled.txt" }))
    end,
    ["dlg-folder"] = function()
        printPath("folder", Dialog:ShowFolderAsync(first, { Title = "Choose folder" }))
    end,
    ["dlg-info"] = function()
        local index, label = Dialog:ShowMessageAsync(first, { Title = "Info", Message = "Hello from Luau" })
        print(`message result: {index} "{label}"`)
    end,
    ["dlg-ask"] = function()
        local index, label = Dialog:ShowMessageAsync(first, {
            Title = "Save",
            Kind = Enum.MessageKind.Warning,
            Message = "Save changes?",
            Buttons = { "Save", "Discard", "Cancel" },
            DefaultButton = 3,
        })
        print(`message result: {index} "{label}"`)
    end,
    ["dlg-error"] = function()
        local index, label = Dialog:ShowMessageAsync(first, {
            Title = "Error",
            Kind = Enum.MessageKind.Error,
            Message = "Something failed",
        })
        print(`message result: {index} "{label}"`)
    end,
}

first.MenuClicked:Connect(function(id, checked)
    if id == "close" then
        first:Close()
    elseif dialogs[id] then
        task.spawn(dialogs[id])
    else
        print(`menu: {id} {checked}`)
    end
end)

first.MouseDown:Connect(function(button, x, y)
    print(`{button.Name} click at {x}, {y}`)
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
