-- instance.lua — the game surface the sandbox fakes.
-- Everything here is local stub data; it exists so scripts that touch
-- common globals can be edited and syntax-checked offline.

print("game:", game.ClassName, game.PlaceId, game.JobId)

local players = game:GetService("Players")
print("players:", #players:GetPlayers(), "local:", players.LocalPlayer.Name)

local camera = workspace.CurrentCamera
print("camera fov:", camera.FieldOfView)

local part = Instance.new("Part")
part.Name = "SandboxPart"
part.Parent = workspace
print("part:", part:GetFullName(), part:IsA("BasePart"), part:IsA("Instance"))
print("children:", #workspace:GetChildren())
