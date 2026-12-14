-- tasks.lua — how the sandbox schedules work.
-- task.spawn runs immediately. task.defer and task.delay queue until the
-- main chunk returns; the sandbox has no scheduler clock, so delay does
-- not wait, it preserves order.

print("main: start")

task.spawn(function()
    print("spawn: inline")
end)

task.defer(function()
    print("defer: after main")
end)

task.delay(1, function()
    print("delay: also after main, in insertion order")
end)

for i = 1, 3 do
    task.defer(function()
        print("deferred", i)
    end)
end

print("main: end")
