-- http.lua — real HTTP from the sandbox.
-- HttpGet is gated: identity 2 and below cannot reach the network.

setidentity(7)
print("identity", getidentity())

local body, err = HttpGet("https://api.github.com/repos/ezurinho/caesium/releases/latest")
if not body then
    warn("request failed:", err)
else
    print("release feed bytes:", #body)
    local tag = string.match(body, '"tag_name"%s*:%s*"([^"]+)"')
    print("latest tag:", tag or "not found")
end

-- Without identity 7 this raises a Luau error and the result frame carries it.
setidentity(2)
local ok, message = pcall(HttpGet, "https://example.com")
print("gated call ok:", ok, "message:", message)
