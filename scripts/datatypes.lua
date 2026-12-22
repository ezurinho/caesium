-- datatypes.lua — Roblox datatypes in the offline sandbox.
-- They are plain Lua tables with metatables and real math.

local a = Vector3.new(1, 2, 3)
local b = Vector3.new(4, 5, 6)
print("vector add:", tostring(a + b))
print("dot:", a:Dot(b), "cross:", tostring(a:Cross(Vector3.new(0, 1, 0))))
print("typeof:", typeof(a), typeof(CFrame.new()))

local cf = CFrame.lookAt(Vector3.new(0, 0, 0), Vector3.new(0, 0, -1))
print("look:", tostring(cf.LookVector))
print("moved:", tostring(CFrame.new(10, 0, 0) * Vector3.new(0, 0, -1)))

print("color:", tostring(Color3.fromRGB(255, 128, 0)), tostring(Color3.fromHex("#00ff00")))
print("udim2:", tostring(UDim2.new(0.5, 10, 1, 20)))
print("enum:", tostring(Enum.KeyCode.E), Enum.KeyCode.E.Name, Enum.KeyCode.E.Value)
print("brick:", BrickColor.new("Really red").Name, BrickColor.new("Really red").Number)

local part = Instance.new("Part")
part.Name = "Base"
local child = Instance.new("Part", part)
child.Name = "Child"
print("part:", tostring(part.Size), part.Anchored, part.Material == Enum.Material.Plastic)
print("isa:", part:IsA("BasePart"), part:IsA("Model"))
local copy = part:Clone()
print("clone:", copy.Name, #copy:GetChildren(), copy:GetChildren()[1].Name)

local rng = Random.new(42)
print("random:", rng:NextInteger(1, 100), rng:NextNumber())
print("ray:", tostring(Ray.new(Vector3.new(0, 0, 0), Vector3.new(0, 0, -2)).Unit))
print("tween:", TweenInfo.new(2).Time, NumberRange.new(1, 3).Max)
