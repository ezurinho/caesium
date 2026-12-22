-- tasks.lua — how the sandbox scheduler works.
-- task.spawn runs right away until its first yield. task.wait yields the
-- thread and the engine wakes it after the real delay. task.defer runs at
-- the end of the current cycle. task.delay waits real time. task.cancel
-- stops a waiting thread.

print("main: start")

task.spawn(function()
    print("spawn: inline")
end)

task.defer(function()
    print("defer: after main")
end)

local cancelled = task.delay(0.05, function()
    print("cancelled: never prints")
end)
task.cancel(cancelled)

task.delay(0.08, function()
    print("delay: after 0.08 s")
end)

for i = 1, 3 do
    task.defer(function()
        print("deferred", i)
    end)
end

local waited = task.wait(0.05)
print("main: waited", waited >= 0.04)
print("main: end")
