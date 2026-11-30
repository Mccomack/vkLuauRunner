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

local function showFile(config)
    local dialog = Instance.new("FileDialog", first)
    for key, value in config do
        (dialog :: any)[key] = value
    end
    dialog.Selected:Connect(function(paths)
        print(`{dialog.Mode} selected {#paths}:`)
        for _, path in paths do
            print("  " .. path)
        end
        dialog:Destroy()
    end)
    dialog.Canceled:Connect(function()
        print(`{dialog.Mode} canceled`)
        dialog:Destroy()
    end)
    dialog:Show()
end

local function showMessage(config)
    local dialog = Instance.new("MessageDialog", first)
    for key, value in config do
        (dialog :: any)[key] = value
    end
    dialog.Result:Connect(function(index, label)
        print(`message result: {index} "{label}"`)
        dialog:Destroy()
    end)
    dialog:Show()
end

local dialogs = {
    ["dlg-open"] = function()
        showFile({ Title = "Open file", Mode = "Open" })
    end,
    ["dlg-open-multi"] = function()
        showFile({
            Title = "Open images",
            Mode = "Open",
            AllowMultiple = true,
            Filters = {
                { Name = "Images", Pattern = "png;jpg;jpeg" },
                { Name = "All files", Pattern = "*" },
            },
        })
    end,
    ["dlg-save"] = function()
        showFile({ Title = "Save file", Mode = "Save", DefaultPath = "untitled.txt" })
    end,
    ["dlg-folder"] = function()
        showFile({ Title = "Choose folder", Mode = "Folder" })
    end,
    ["dlg-info"] = function()
        showMessage({ Title = "Info", Message = "Hello from Luau" })
    end,
    ["dlg-ask"] = function()
        showMessage({
            Title = "Save",
            Kind = "Warning",
            Message = "Save changes?",
            Buttons = { "Save", "Discard", "Cancel" },
            DefaultButton = 3,
        })
    end,
    ["dlg-error"] = function()
        showMessage({ Title = "Error", Kind = "Error", Message = "Something failed" })
    end,
}

first.MenuClicked:Connect(function(id, checked)
    if id == "close" then
        first:Close()
    elseif dialogs[id] then
        dialogs[id]()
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
