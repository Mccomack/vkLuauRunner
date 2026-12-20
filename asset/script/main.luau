local main = Instance.new("Window", { Title = "thisistitle", Size = Vector2.new(600, 400) })
main.FpsLimit = 60
main.VSync = true

local f = Instance.new("ScreenGui", { Parent = main })
local ff = Instance.new("Frame", { Parent = f })
ff.Position = UDim2.fromScale(0.5, 0.5)
ff.Size = UDim2.fromOffset(50, 50)
ff.AnchorPoint = Vector2.new(0.5, 0.5)

local txt = Instance.new("TextButton", { Parent = ff })
txt.Text = "as"
txt.Size = ff.Size
txt.MouseButton1Click:Connect(function()
    local new = Instance.new("Window", { Title = "helo wld", Size = Vector2.new(50, 50) })
    new.FpsLimit = -1
    new.VSync = false

    local smth; smth = function()
        new.VSync = not new.VSync
        task.delay(3, smth)
    end

    task.delay(3, smth)
end)

main.Opacity = 0.5
