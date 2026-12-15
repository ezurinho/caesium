-- Workspace file API walkthrough.
-- Every path is relative to the Caesium workspace folder; absolute paths,
-- drive letters and ".." are refused.

local dir = "demo"
if isfolder(dir) then
    for _, entry in ipairs(listfiles(dir)) do
        if isfile(entry) then delfile(entry) end
    end
else
    makefolder(dir)
end

writefile(dir .. "/greeting.txt", "hello")
appendfile(dir .. "/greeting.txt", ", world\n")
print("readfile:", string.gsub(readfile(dir .. "/greeting.txt"), "\n", "\\n"))
print("isfile:", isfile(dir .. "/greeting.txt"), "isfolder:", isfolder(dir), "missing:", isfile("nope.txt"))

writefile(dir .. "/module.lua", "return function(name)\n    print('module says', name)\nend\n")
local factory = loadfile(dir .. "/module.lua")
print("loadfile type:", type(factory))
factory()("caesium")

writefile(dir .. "/run.lua", "print('dofile ran')\n")
dofile(dir .. "/run.lua")

local broken, message = loadfile("demo/greeting.txt")
print("broken chunk:", broken == nil, message ~= nil)

for _, entry in ipairs(listfiles(dir)) do
    print("entry:", entry)
end

print("traversal blocked:", not pcall(readfile, "../outside.txt"))
print("absolute blocked:", not pcall(readfile, "C:/Windows/win.ini"))

rconsoleprint("via rconsoleprint")
rconsoleinfo("via rconsoleinfo")
rconsolewarn("via rconsolewarn")
rconsoleerr("via rconsoleerr")
setclipboard("caesium clipboard test")
print("tick:", type(tick()), "request:", type(request))
setidentity(7)
local response = request({ Url = "https://example.com/", Method = "GET" })
print("request status:", response.StatusCode, "bytes:", #response.Body)
setidentity(2)
