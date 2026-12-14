-- hello.lua — the first thing to run in a fresh sandbox.
-- Attach the sandbox (Ctrl+Shift+S or --sandbox), then press F5.

local executor, build = identifyexecutor()
print(executor, build)
print("identity", getidentity())

local totals = {}
for i = 1, 5 do
    totals[i] = i * i
end
print("squares", table.concat(totals, " "))

warn("this line is a warning and shows in amber")
