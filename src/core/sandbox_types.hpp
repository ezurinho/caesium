#pragma once

namespace cae {

// Roblox datatypes for the offline sandbox: Vector3, Vector2, CFrame, Color3,
// UDim, UDim2, Enum, BrickColor, TweenInfo, number and color sequences, Ray,
// Region3, Rect, Random, fonts, axes, faces and the int16 vectors. The BrickColor
// rows come from the official Roblox creator docs table.
inline constexpr const char* kTypesBootstrap = R"CAELUA(-- Roblox datatypes for the offline sandbox. They are plain Lua tables with
-- metatables: the math works, nothing talks to an engine.

local function clamp(value, low, high)
    if value < low then return low end
    if value > high then return high end
    return value
end

local function numstr(value)
    if value ~= value then return "nan" end
    if value == math.huge then return "inf" end
    if value == -math.huge then return "-inf" end
    if value == 0 then return "0" end
    if value == math.floor(value) and math.abs(value) < 1e15 then
        return string.format("%d", value)
    end
    local text = string.format("%.3f", value)
    text = text:gsub("0+$", ""):gsub("%.$", "")
    if text == "-0" then text = "0" end
    return text
end

-- Vector3 ------------------------------------------------------------------

Vector3 = {}
local V3 = {}
local v3methods = {}

local function v3(x, y, z)
    return setmetatable({ X = x or 0, Y = y or 0, Z = z or 0 }, V3)
end

function Vector3.new(x, y, z)
    return v3(tonumber(x) or 0, tonumber(y) or 0, tonumber(z) or 0)
end

Vector3.zero = v3(0, 0, 0)
Vector3.one = v3(1, 1, 1)
Vector3.xAxis = v3(1, 0, 0)
Vector3.yAxis = v3(0, 1, 0)
Vector3.zAxis = v3(0, 0, 1)

function Vector3.FromNormalId(normal)
    local name = type(normal) == "table" and normal.Name or tostring(normal)
    if name == "Right" then return v3(1, 0, 0) end
    if name == "Left" then return v3(-1, 0, 0) end
    if name == "Top" then return v3(0, 1, 0) end
    if name == "Bottom" then return v3(0, -1, 0) end
    if name == "Back" then return v3(0, 0, 1) end
    if name == "Front" then return v3(0, 0, -1) end
    return v3(0, 0, 0)
end

function Vector3.FromAxis(axis)
    local name = type(axis) == "table" and axis.Name or tostring(axis)
    if name == "X" then return v3(1, 0, 0) end
    if name == "Y" then return v3(0, 1, 0) end
    if name == "Z" then return v3(0, 0, 1) end
    return v3(0, 0, 0)
end

V3.__type = "Vector3"
V3.__index = function(self, key)
    if key == "x" then return rawget(self, "X") end
    if key == "y" then return rawget(self, "Y") end
    if key == "z" then return rawget(self, "Z") end
    if key == "Magnitude" then
        local x, y, z = rawget(self, "X"), rawget(self, "Y"), rawget(self, "Z")
        return math.sqrt(x * x + y * y + z * z)
    end
    if key == "Unit" then
        local x, y, z = rawget(self, "X"), rawget(self, "Y"), rawget(self, "Z")
        local length = math.sqrt(x * x + y * y + z * z)
        if length == 0 then return v3(0, 0, 0) end
        return v3(x / length, y / length, z / length)
    end
    return v3methods[key]
end

function v3methods:Dot(other)
    return self.X * other.X + self.Y * other.Y + self.Z * other.Z
end

function v3methods:Cross(other)
    return v3(self.Y * other.Z - self.Z * other.Y,
              self.Z * other.X - self.X * other.Z,
              self.X * other.Y - self.Y * other.X)
end

function v3methods:Lerp(other, alpha)
    return v3(self.X + (other.X - self.X) * alpha,
              self.Y + (other.Y - self.Y) * alpha,
              self.Z + (other.Z - self.Z) * alpha)
end

function v3methods:Abs() return v3(math.abs(self.X), math.abs(self.Y), math.abs(self.Z)) end
function v3methods:Ceil() return v3(math.ceil(self.X), math.ceil(self.Y), math.ceil(self.Z)) end
function v3methods:Floor() return v3(math.floor(self.X), math.floor(self.Y), math.floor(self.Z)) end

function v3methods:Sign()
    local function sign(value)
        if value > 0 then return 1 end
        if value < 0 then return -1 end
        return 0
    end
    return v3(sign(self.X), sign(self.Y), sign(self.Z))
end

function v3methods:Min(other)
    return v3(math.min(self.X, other.X), math.min(self.Y, other.Y), math.min(self.Z, other.Z))
end

function v3methods:Max(other)
    return v3(math.max(self.X, other.X), math.max(self.Y, other.Y), math.max(self.Z, other.Z))
end

function v3methods:FuzzyEq(other, epsilon)
    epsilon = epsilon or 1e-5
    return math.abs(self.X - other.X) <= epsilon and math.abs(self.Y - other.Y) <= epsilon
        and math.abs(self.Z - other.Z) <= epsilon
end

function v3methods:Angle(other, axis)
    local a = self.Unit
    local b = other.Unit
    local dot = clamp(a:Dot(b), -1, 1)
    local angle = math.acos(dot)
    if axis ~= nil and a:Cross(b):Dot(axis) < 0 then
        angle = -angle
    end
    return angle
end

V3.__add = function(a, b) return v3(a.X + b.X, a.Y + b.Y, a.Z + b.Z) end
V3.__sub = function(a, b) return v3(a.X - b.X, a.Y - b.Y, a.Z - b.Z) end
V3.__unm = function(a) return v3(-a.X, -a.Y, -a.Z) end
V3.__mul = function(a, b)
    if type(a) == "number" then return v3(a * b.X, a * b.Y, a * b.Z) end
    if type(b) == "number" then return v3(a.X * b, a.Y * b, a.Z * b) end
    return v3(a.X * b.X, a.Y * b.Y, a.Z * b.Z)
end
V3.__div = function(a, b)
    if type(b) == "number" then return v3(a.X / b, a.Y / b, a.Z / b) end
    if type(a) == "number" then return v3(a / b.X, a / b.Y, a / b.Z) end
    return v3(a.X / b.X, a.Y / b.Y, a.Z / b.Z)
end
V3.__eq = function(a, b) return a.X == b.X and a.Y == b.Y and a.Z == b.Z end
V3.__tostring = function(a) return numstr(a.X) .. ", " .. numstr(a.Y) .. ", " .. numstr(a.Z) end

-- Vector2 ------------------------------------------------------------------

Vector2 = {}
local V2 = {}
local v2methods = {}

local function v2(x, y)
    return setmetatable({ X = x or 0, Y = y or 0 }, V2)
end

function Vector2.new(x, y)
    return v2(tonumber(x) or 0, tonumber(y) or 0)
end

Vector2.zero = v2(0, 0)
Vector2.one = v2(1, 1)
Vector2.xAxis = v2(1, 0)
Vector2.yAxis = v2(0, 1)

function Vector2.FromNormalId(normal)
    local name = type(normal) == "table" and normal.Name or tostring(normal)
    if name == "Right" then return v2(1, 0) end
    if name == "Left" then return v2(-1, 0) end
    if name == "Top" then return v2(0, 1) end
    if name == "Bottom" then return v2(0, -1) end
    return v2(0, 0)
end

function Vector2.FromAxis(axis)
    local name = type(axis) == "table" and axis.Name or tostring(axis)
    if name == "X" then return v2(1, 0) end
    if name == "Y" then return v2(0, 1) end
    return v2(0, 0)
end

V2.__type = "Vector2"
V2.__index = function(self, key)
    if key == "x" then return rawget(self, "X") end
    if key == "y" then return rawget(self, "Y") end
    if key == "Magnitude" then
        local x, y = rawget(self, "X"), rawget(self, "Y")
        return math.sqrt(x * x + y * y)
    end
    if key == "Unit" then
        local x, y = rawget(self, "X"), rawget(self, "Y")
        local length = math.sqrt(x * x + y * y)
        if length == 0 then return v2(0, 0) end
        return v2(x / length, y / length)
    end
    return v2methods[key]
end

function v2methods:Dot(other) return self.X * other.X + self.Y * other.Y end
function v2methods:Cross(other) return self.X * other.Y - self.Y * other.X end
function v2methods:Lerp(other, alpha)
    return v2(self.X + (other.X - self.X) * alpha, self.Y + (other.Y - self.Y) * alpha)
end
function v2methods:Abs() return v2(math.abs(self.X), math.abs(self.Y)) end
function v2methods:Ceil() return v2(math.ceil(self.X), math.ceil(self.Y)) end
function v2methods:Floor() return v2(math.floor(self.X), math.floor(self.Y)) end
function v2methods:Sign()
    local function sign(value)
        if value > 0 then return 1 end
        if value < 0 then return -1 end
        return 0
    end
    return v2(sign(self.X), sign(self.Y))
end
function v2methods:Min(other) return v2(math.min(self.X, other.X), math.min(self.Y, other.Y)) end
function v2methods:Max(other) return v2(math.max(self.X, other.X), math.max(self.Y, other.Y)) end
function v2methods:Angle(other, axis)
    local a = self.Unit
    local b = other.Unit
    local dot = clamp(a:Dot(b), -1, 1)
    local angle = math.acos(dot)
    if axis ~= nil and a:Cross(b) * axis < 0 then
        angle = -angle
    end
    return angle
end

V2.__add = function(a, b) return v2(a.X + b.X, a.Y + b.Y) end
V2.__sub = function(a, b) return v2(a.X - b.X, a.Y - b.Y) end
V2.__unm = function(a) return v2(-a.X, -a.Y) end
V2.__mul = function(a, b)
    if type(a) == "number" then return v2(a * b.X, a * b.Y) end
    if type(b) == "number" then return v2(a.X * b, a.Y * b) end
    return v2(a.X * b.X, a.Y * b.Y)
end
V2.__div = function(a, b)
    if type(b) == "number" then return v2(a.X / b, a.Y / b) end
    if type(a) == "number" then return v2(a / b.X, a / b.Y) end
    return v2(a.X / b.X, a.Y / b.Y)
end
V2.__eq = function(a, b) return a.X == b.X and a.Y == b.Y end
V2.__tostring = function(a) return numstr(a.X) .. ", " .. numstr(a.Y) end

-- Color3 -------------------------------------------------------------------

Color3 = {}
local C3 = {}
local c3methods = {}

local function c3(r, g, b)
    return setmetatable({ R = r or 0, G = g or 0, B = b or 0 }, C3)
end

function Color3.new(r, g, b)
    return c3(clamp(tonumber(r) or 0, 0, 1), clamp(tonumber(g) or 0, 0, 1),
              clamp(tonumber(b) or 0, 0, 1))
end

function Color3.fromRGB(r, g, b)
    if g == nil and b == nil then
        g = r
        b = r
    end
    return c3(clamp((tonumber(r) or 0) / 255, 0, 1), clamp((tonumber(g) or 0) / 255, 0, 1),
              clamp((tonumber(b) or 0) / 255, 0, 1))
end

function Color3.fromHSV(h, s, v)
    h = (tonumber(h) or 0) % 1
    s = clamp(tonumber(s) or 0, 0, 1)
    v = clamp(tonumber(v) or 0, 0, 1)
    local sector = math.floor(h * 6) % 6
    local f = h * 6 - math.floor(h * 6)
    local p = v * (1 - s)
    local q = v * (1 - f * s)
    local t = v * (1 - (1 - f) * s)
    if sector == 0 then return c3(v, t, p) end
    if sector == 1 then return c3(q, v, p) end
    if sector == 2 then return c3(p, v, t) end
    if sector == 3 then return c3(p, q, v) end
    if sector == 4 then return c3(t, p, v) end
    return c3(v, p, q)
end

function Color3.fromHex(hex)
    local text = tostring(hex or ""):gsub("#", "")
    if #text == 3 then
        text = text:sub(1, 1):rep(2) .. text:sub(2, 2):rep(2) .. text:sub(3, 3):rep(2)
    end
    local r = tonumber(text:sub(1, 2), 16) or 0
    local g = tonumber(text:sub(3, 4), 16) or 0
    local b = tonumber(text:sub(5, 6), 16) or 0
    return c3(r / 255, g / 255, b / 255)
end

C3.__type = "Color3"
C3.__index = c3methods

function c3methods:ToHSV()
    local r, g, b = self.R, self.G, self.B
    local high = math.max(r, g, b)
    local low = math.min(r, g, b)
    local delta = high - low
    local h, s = 0, 0
    if high > 0 then s = delta / high end
    if delta > 0 then
        if high == r then h = ((g - b) / delta) % 6
        elseif high == g then h = (b - r) / delta + 2
        else h = (r - g) / delta + 4 end
        h = h / 6
        if h < 0 then h = h + 1 end
    end
    return h, s, high
end

function c3methods:Lerp(other, alpha)
    return c3(self.R + (other.R - self.R) * alpha, self.G + (other.G - self.G) * alpha,
              self.B + (other.B - self.B) * alpha)
end

C3.__eq = function(a, b) return a.R == b.R and a.G == b.G and a.B == b.B end
C3.__tostring = function(a)
    return numstr(a.R) .. ", " .. numstr(a.G) .. ", " .. numstr(a.B)
end

-- UDim and UDim2 -----------------------------------------------------------

UDim = {}
local UD = {}
local udmethods = {}
local function ud(scale, offset)
    return setmetatable({ Scale = scale or 0, Offset = offset or 0 }, UD)
end
function UDim.new(scale, offset) return ud(tonumber(scale) or 0, tonumber(offset) or 0) end
UD.__type = "UDim"
UD.__index = udmethods
UD.__add = function(a, b) return ud(a.Scale + b.Scale, a.Offset + b.Offset) end
UD.__sub = function(a, b) return ud(a.Scale - b.Scale, a.Offset - b.Offset) end
UD.__unm = function(a) return ud(-a.Scale, -a.Offset) end
UD.__eq = function(a, b) return a.Scale == b.Scale and a.Offset == b.Offset end
UD.__tostring = function(a) return numstr(a.Scale) .. ", " .. numstr(a.Offset) end
function udmethods:Lerp(other, alpha)
    return ud(self.Scale + (other.Scale - self.Scale) * alpha,
              self.Offset + (other.Offset - self.Offset) * alpha)
end

UDim2 = {}
local UD2 = {}
local ud2methods = {}
local function ud2(x, y) return setmetatable({ X = x or UDim.new(), Y = y or UDim.new() }, UD2) end
function UDim2.new(xs, xo, ys, yo)
    if type(xs) == "table" and getmetatable(xs) == UD then return ud2(xs, ys) end
    return ud2(UDim.new(xs, xo), UDim.new(ys, yo))
end
function UDim2.fromScale(x, y) return ud2(UDim.new(x, 0), UDim.new(y, 0)) end
function UDim2.fromOffset(x, y) return ud2(UDim.new(0, x), UDim.new(0, y)) end
UD2.__type = "UDim2"
UD2.__index = function(self, key)
    if key == "Width" then return rawget(self, "X") end
    if key == "Height" then return rawget(self, "Y") end
    return ud2methods[key]
end
UD2.__add = function(a, b) return ud2(a.X + b.X, a.Y + b.Y) end
UD2.__sub = function(a, b) return ud2(a.X - b.X, a.Y - b.Y) end
UD2.__unm = function(a) return ud2(-a.X, -a.Y) end
UD2.__eq = function(a, b) return a.X == b.X and a.Y == b.Y end
UD2.__tostring = function(a)
    return "{" .. tostring(a.X) .. "}, {" .. tostring(a.Y) .. "}"
end
function ud2methods:Lerp(other, alpha)
    return ud2(self.X:Lerp(other.X, alpha), self.Y:Lerp(other.Y, alpha))
end

-- Enum ---------------------------------------------------------------------

do
    local enumTypes = {}
    local EnumType = {}
    local EnumItem = {}

    EnumType.__index = function(self, key)
        if key == "GetEnumItems" then
            return function()
                local copy = {}
                for index, item in ipairs(rawget(self, "_items")) do copy[index] = item end
                return copy
            end
        end
        local byName = rawget(self, "_itemsByName")
        local item = byName[key]
        if not item then
            local items = rawget(self, "_items")
            item = setmetatable({ Name = key, Value = #items + 1, EnumType = self }, EnumItem)
            byName[key] = item
            table.insert(items, item)
        end
        return item
    end
    EnumType.__tostring = function(self) return "Enum." .. rawget(self, "Name") end

    EnumItem.__type = "EnumItem"
    EnumItem.__tostring = function(self)
        return "Enum." .. rawget(self.EnumType, "Name") .. "." .. self.Name
    end

    Enum = setmetatable({}, {
        __index = function(_, name)
            local enumType = enumTypes[name]
            if not enumType then
                enumType = setmetatable({ Name = name, _items = {}, _itemsByName = {} }, EnumType)
                enumTypes[name] = enumType
            end
            return enumType
        end,
        __tostring = function() return "Enum" end,
    })

    -- Fills an enum with the real item names from the API dump, in dump
    -- order. Value is the 1-based position in that list.
    function __caesiumRegisterEnums(rows)
        for enumName, items in pairs(rows) do
            local enumType = Enum[enumName]
            local list = rawget(enumType, "_items")
            local byName = rawget(enumType, "_itemsByName")
            for index, itemName in ipairs(items) do
                if not byName[itemName] then
                    local item = setmetatable(
                        { Name = itemName, Value = index, EnumType = enumType }, EnumItem)
                    byName[itemName] = item
                    table.insert(list, item)
                end
            end
        end
    end
end

-- BrickColor ---------------------------------------------------------------

BrickColor = {}
do
    local brickByNumber = {}
    local brickByName = {}
    local BC = {}
    local BCmethods = {}
    local rows = {
    {1, "White", 242, 243, 243},
    {2, "Grey", 161, 165, 162},
    {3, "Light yellow", 249, 233, 153},
    {5, "Brick yellow", 215, 197, 154},
    {6, "Light green (Mint)", 194, 218, 184},
    {9, "Light reddish violet", 232, 186, 200},
    {11, "Pastel Blue", 128, 187, 219},
    {12, "Light orange brown", 203, 132, 66},
    {18, "Nougat", 204, 142, 105},
    {21, "Bright red", 196, 40, 28},
    {22, "Med. reddish violet", 196, 112, 160},
    {23, "Bright blue", 13, 105, 172},
    {24, "Bright yellow", 245, 205, 48},
    {25, "Earth orange", 98, 71, 50},
    {26, "Black", 27, 42, 53},
    {27, "Dark grey", 109, 110, 108},
    {28, "Dark green", 40, 127, 71},
    {29, "Medium green", 161, 196, 140},
    {36, "Lig. Yellowich orange", 243, 207, 155},
    {37, "Bright green", 75, 151, 75},
    {38, "Dark orange", 160, 95, 53},
    {39, "Light bluish violet", 193, 202, 222},
    {40, "Transparent", 236, 236, 236},
    {41, "Tr. Red", 205, 84, 75},
    {42, "Tr. Lg blue", 193, 223, 240},
    {43, "Tr. Blue", 123, 182, 232},
    {44, "Tr. Yellow", 247, 241, 141},
    {45, "Light blue", 180, 210, 228},
    {47, "Tr. Flu. Reddish orange", 217, 133, 108},
    {48, "Tr. Green", 132, 182, 141},
    {49, "Tr. Flu. Green", 248, 241, 132},
    {50, "Phosph. White", 236, 232, 222},
    {100, "Light red", 238, 196, 182},
    {101, "Medium red", 218, 134, 122},
    {102, "Medium blue", 110, 153, 202},
    {103, "Light grey", 199, 193, 183},
    {104, "Bright violet", 107, 50, 124},
    {105, "Br. yellowish orange", 226, 155, 64},
    {106, "Bright orange", 218, 133, 65},
    {107, "Bright bluish green", 0, 143, 156},
    {108, "Earth yellow", 104, 92, 67},
    {110, "Bright bluish violet", 67, 84, 147},
    {111, "Tr. Brown", 191, 183, 177},
    {112, "Medium bluish violet", 104, 116, 172},
    {113, "Tr. Medi. reddish violet", 229, 173, 200},
    {115, "Med. yellowish green", 199, 210, 60},
    {116, "Med. bluish green", 85, 165, 175},
    {118, "Light bluish green", 183, 215, 213},
    {119, "Br. yellowish green", 164, 189, 71},
    {120, "Lig. yellowish green", 217, 228, 167},
    {121, "Med. yellowish orange", 231, 172, 88},
    {123, "Br. reddish orange", 211, 111, 76},
    {124, "Bright reddish violet", 146, 57, 120},
    {125, "Light orange", 234, 184, 146},
    {126, "Tr. Bright bluish violet", 165, 165, 203},
    {127, "Gold", 220, 188, 129},
    {128, "Dark nougat", 174, 122, 89},
    {131, "Silver", 156, 163, 168},
    {133, "Neon orange", 213, 115, 61},
    {134, "Neon green", 216, 221, 86},
    {135, "Sand blue", 116, 134, 157},
    {136, "Sand violet", 135, 124, 144},
    {137, "Medium orange", 224, 152, 100},
    {138, "Sand yellow", 149, 138, 115},
    {140, "Earth blue", 32, 58, 86},
    {141, "Earth green", 39, 70, 45},
    {143, "Tr. Flu. Blue", 207, 226, 247},
    {145, "Sand blue metallic", 121, 136, 161},
    {146, "Sand violet metallic", 149, 142, 163},
    {147, "Sand yellow metallic", 147, 135, 103},
    {148, "Dark grey metallic", 87, 88, 87},
    {149, "Black metallic", 22, 29, 50},
    {150, "Light grey metallic", 171, 173, 172},
    {151, "Sand green", 120, 144, 130},
    {153, "Sand red", 149, 121, 119},
    {154, "Dark red", 123, 46, 47},
    {157, "Tr. Flu. Yellow", 255, 246, 123},
    {158, "Tr. Flu. Red", 225, 164, 194},
    {168, "Gun metallic", 117, 108, 98},
    {176, "Red flip/flop", 151, 105, 91},
    {178, "Yellow flip/flop", 180, 132, 85},
    {179, "Silver flip/flop", 137, 135, 136},
    {180, "Curry", 215, 169, 75},
    {190, "Fire Yellow", 249, 214, 46},
    {191, "Flame yellowish orange", 232, 171, 45},
    {192, "Reddish brown", 105, 64, 40},
    {193, "Flame reddish orange", 207, 96, 36},
    {194, "Medium stone grey", 163, 162, 165},
    {195, "Royal blue", 70, 103, 164},
    {196, "Dark Royal blue", 35, 71, 139},
    {198, "Bright reddish lilac", 142, 66, 133},
    {199, "Dark stone grey", 99, 95, 98},
    {200, "Lemon metalic", 130, 138, 93},
    {208, "Light stone grey", 229, 228, 223},
    {209, "Dark Curry", 176, 142, 68},
    {210, "Faded green", 112, 149, 120},
    {211, "Turquoise", 121, 181, 181},
    {212, "Light Royal blue", 159, 195, 233},
    {213, "Medium Royal blue", 108, 129, 183},
    {216, "Rust", 144, 76, 42},
    {217, "Brown", 124, 92, 70},
    {218, "Reddish lilac", 150, 112, 159},
    {219, "Lilac", 107, 98, 155},
    {220, "Light lilac", 167, 169, 206},
    {221, "Bright purple", 205, 98, 152},
    {222, "Light purple", 228, 173, 200},
    {223, "Light pink", 220, 144, 149},
    {224, "Light brick yellow", 240, 213, 160},
    {225, "Warm yellowish orange", 235, 184, 127},
    {226, "Cool yellow", 253, 234, 141},
    {232, "Dove blue", 125, 187, 221},
    {268, "Medium lilac", 52, 43, 117},
    {301, "Slime green", 80, 109, 84},
    {302, "Smoky grey", 91, 93, 105},
    {303, "Dark blue", 0, 16, 176},
    {304, "Parsley green", 44, 101, 29},
    {305, "Steel blue", 82, 124, 174},
    {306, "Storm blue", 51, 88, 130},
    {307, "Lapis", 16, 42, 220},
    {308, "Dark indigo", 61, 21, 133},
    {309, "Sea green", 52, 142, 64},
    {310, "Shamrock", 91, 154, 76},
    {311, "Fossil", 159, 161, 172},
    {312, "Mulberry", 89, 34, 89},
    {313, "Forest green", 31, 128, 29},
    {314, "Cadet blue", 159, 173, 192},
    {315, "Electric blue", 9, 137, 207},
    {316, "Eggplant", 123, 0, 123},
    {317, "Moss", 124, 156, 107},
    {318, "Artichoke", 138, 171, 133},
    {319, "Sage green", 185, 196, 177},
    {320, "Ghost grey", 202, 203, 209},
    {321, "Lilac", 167, 94, 155},
    {322, "Plum", 123, 47, 123},
    {323, "Olivine", 148, 190, 129},
    {324, "Laurel green", 168, 189, 153},
    {325, "Quill grey", 223, 223, 222},
    {327, "Crimson", 151, 0, 0},
    {328, "Mint", 177, 229, 166},
    {329, "Baby blue", 152, 194, 219},
    {330, "Carnation pink", 255, 152, 220},
    {331, "Persimmon", 255, 89, 89},
    {332, "Maroon", 117, 0, 0},
    {333, "Gold", 239, 184, 56},
    {334, "Daisy orange", 248, 217, 109},
    {335, "Pearl", 231, 231, 236},
    {336, "Fog", 199, 212, 228},
    {337, "Salmon", 255, 148, 148},
    {338, "Terra Cotta", 190, 104, 98},
    {339, "Cocoa", 86, 36, 36},
    {340, "Wheat", 241, 231, 199},
    {341, "Buttermilk", 254, 243, 187},
    {342, "Mauve", 224, 178, 208},
    {343, "Sunrise", 212, 144, 189},
    {344, "Tawny", 150, 85, 85},
    {345, "Rust", 143, 76, 42},
    {346, "Cashmere", 211, 190, 150},
    {347, "Khaki", 226, 220, 188},
    {348, "Lily white", 237, 234, 234},
    {349, "Seashell", 233, 218, 218},
    {350, "Burgundy", 136, 62, 62},
    {351, "Cork", 188, 155, 93},
    {352, "Burlap", 199, 172, 120},
    {353, "Beige", 202, 191, 163},
    {354, "Oyster", 187, 179, 178},
    {355, "Pine Cone", 108, 88, 75},
    {356, "Fawn brown", 160, 132, 79},
    {357, "Hurricane grey", 149, 137, 136},
    {358, "Cloudy grey", 171, 168, 158},
    {359, "Linen", 175, 148, 131},
    {360, "Copper", 150, 103, 102},
    {361, "Medium brown", 86, 66, 54},
    {362, "Bronze", 126, 104, 63},
    {363, "Flint", 105, 102, 92},
    {364, "Dark taupe", 90, 76, 66},
    {365, "Burnt Sienna", 106, 57, 9},
    {1001, "Institutional white", 248, 248, 248},
    {1002, "Mid gray", 205, 205, 205},
    {1003, "Really black", 17, 17, 17},
    {1004, "Really red", 255, 0, 0},
    {1005, "Deep orange", 255, 176, 0},
    {1006, "Alder", 180, 128, 255},
    {1007, "Dusty Rose", 163, 75, 75},
    {1008, "Olive", 193, 190, 66},
    {1009, "New Yeller", 255, 255, 0},
    {1010, "Really blue", 0, 0, 255},
    {1011, "Navy blue", 0, 32, 96},
    {1012, "Deep blue", 33, 84, 185},
    {1013, "Cyan", 4, 175, 236},
    {1014, "CGA brown", 170, 85, 0},
    {1015, "Magenta", 170, 0, 170},
    {1016, "Pink", 255, 102, 204},
    {1017, "Deep orange", 255, 175, 0},
    {1018, "Teal", 18, 238, 212},
    {1019, "Toothpaste", 0, 255, 255},
    {1020, "Lime green", 0, 255, 0},
    {1021, "Camo", 58, 125, 21},
    {1022, "Grime", 127, 142, 100},
    {1023, "Lavender", 140, 91, 159},
    {1024, "Pastel light blue", 175, 221, 255},
    {1025, "Pastel orange", 255, 201, 201},
    {1026, "Pastel violet", 177, 167, 255},
    {1027, "Pastel blue-green", 159, 243, 233},
    {1028, "Pastel green", 204, 255, 204},
    {1029, "Pastel yellow", 255, 255, 204},
    {1030, "Pastel brown", 255, 204, 153},
    {1031, "Royal purple", 98, 37, 209},
    {1032, "Hot pink", 255, 0, 191},
    }
    local function bc_new(number, name, r, g, b)
        return setmetatable({
            Number = number,
            Name = name,
            r = r / 255,
            g = g / 255,
            b = b / 255,
            Color = Color3.fromRGB(r, g, b),
        }, BC)
    end
    for _, row in ipairs(rows) do
        local item = bc_new(row[1], row[2], row[3], row[4], row[5])
        brickByNumber[row[1]] = item
        if brickByName[row[2]] == nil then brickByName[row[2]] = item end
    end
    local gray = bc_new(194, "Medium stone grey", 163, 162, 165)
    brickByNumber[194] = gray
    if brickByName["Medium stone grey"] == nil then brickByName["Medium stone grey"] = gray end

    function BrickColor.new(value)
        if type(value) == "number" then
            return brickByNumber[value] or brickByNumber[194]
        end
        local name = tostring(value)
        return brickByName[name]
            or brickByName[name:sub(1, 1):upper() .. name:sub(2)]
            or brickByNumber[194]
    end

    function BrickColor.fromRGB(r, g, b)
        local target = Color3.fromRGB(r, g, b)
        local best = gray
        local bestDistance = math.huge
        for _, item in pairs(brickByNumber) do
            local dr = item.r - target.R
            local dg = item.g - target.G
            local db = item.b - target.B
            local distance = dr * dr + dg * dg + db * db
            if distance < bestDistance then
                bestDistance = distance
                best = item
            end
        end
        return best
    end

    function BrickColor.fromHex(hex) return BrickColor.fromRGB(Color3.fromHex(hex)) end

    function BrickColor.Random()
        local numbers = {}
        for number in pairs(brickByNumber) do table.insert(numbers, number) end
        table.sort(numbers)
        return brickByNumber[numbers[math.random(1, #numbers)]]
    end

    local function named(name) return function() return BrickColor.new(name) end end
    BrickColor.White = named("White")
    BrickColor.Gray = named("Medium stone grey")
    BrickColor.Black = named("Black")
    BrickColor.Red = named("Really red")
    BrickColor.Blue = named("Bright blue")
    BrickColor.Green = named("Bright green")
    BrickColor.Yellow = named("Bright yellow")

    BC.__type = "BrickColor"
    BC.__index = BCmethods
    BC.__eq = function(a, b) return a.Number == b.Number end
    BC.__tostring = function(a) return a.Name end
end

-- CFrame -------------------------------------------------------------------

CFrame = {}
local CF = {}
local cfmethods = {}

local function cf_new(x, y, z, r00, r01, r02, r10, r11, r12, r20, r21, r22)
    return setmetatable({
        X = x, Y = y, Z = z,
        R00 = r00, R01 = r01, R02 = r02,
        R10 = r10, R11 = r11, R12 = r12,
        R20 = r20, R21 = r21, R22 = r22,
    }, CF)
end

local function cf_identity() return cf_new(0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1) end

local function cf_rotation_only(cf)
    return cf_new(0, 0, 0, cf.R00, cf.R01, cf.R02, cf.R10, cf.R11, cf.R12, cf.R20, cf.R21, cf.R22)
end

local function cf_rot_apply(cf, vector)
    return v3(cf.R00 * vector.X + cf.R01 * vector.Y + cf.R02 * vector.Z,
              cf.R10 * vector.X + cf.R11 * vector.Y + cf.R12 * vector.Z,
              cf.R20 * vector.X + cf.R21 * vector.Y + cf.R22 * vector.Z)
end

local function cf_compose(a, b)
    local r00 = a.R00 * b.R00 + a.R01 * b.R10 + a.R02 * b.R20
    local r01 = a.R00 * b.R01 + a.R01 * b.R11 + a.R02 * b.R21
    local r02 = a.R00 * b.R02 + a.R01 * b.R12 + a.R02 * b.R22
    local r10 = a.R10 * b.R00 + a.R11 * b.R10 + a.R12 * b.R20
    local r11 = a.R10 * b.R01 + a.R11 * b.R11 + a.R12 * b.R21
    local r12 = a.R10 * b.R02 + a.R11 * b.R12 + a.R12 * b.R22
    local r20 = a.R20 * b.R00 + a.R21 * b.R10 + a.R22 * b.R20
    local r21 = a.R20 * b.R01 + a.R21 * b.R11 + a.R22 * b.R21
    local r22 = a.R20 * b.R02 + a.R21 * b.R12 + a.R22 * b.R22
    local x = a.R00 * b.X + a.R01 * b.Y + a.R02 * b.Z + a.X
    local y = a.R10 * b.X + a.R11 * b.Y + a.R12 * b.Z + a.Y
    local z = a.R20 * b.X + a.R21 * b.Y + a.R22 * b.Z + a.Z
    return cf_new(x, y, z, r00, r01, r02, r10, r11, r12, r20, r21, r22)
end

local function cf_inverse(cf)
    local r00, r01, r02 = cf.R00, cf.R10, cf.R20
    local r10, r11, r12 = cf.R01, cf.R11, cf.R21
    local r20, r21, r22 = cf.R02, cf.R12, cf.R22
    local x = -(r00 * cf.X + r01 * cf.Y + r02 * cf.Z)
    local y = -(r10 * cf.X + r11 * cf.Y + r12 * cf.Z)
    local z = -(r20 * cf.X + r21 * cf.Y + r22 * cf.Z)
    return cf_new(x, y, z, r00, r01, r02, r10, r11, r12, r20, r21, r22)
end

local function quat_from_matrix(cf)
    local m00, m01, m02 = cf.R00, cf.R01, cf.R02
    local m10, m11, m12 = cf.R10, cf.R11, cf.R12
    local m20, m21, m22 = cf.R20, cf.R21, cf.R22
    local trace = m00 + m11 + m22
    local x, y, z, w
    if trace > 0 then
        local s = math.sqrt(trace + 1) * 2
        w = 0.25 * s
        x = (m21 - m12) / s
        y = (m02 - m20) / s
        z = (m10 - m01) / s
    elseif m00 > m11 and m00 > m22 then
        local s = math.sqrt(1 + m00 - m11 - m22) * 2
        w = (m21 - m12) / s
        x = 0.25 * s
        y = (m01 + m10) / s
        z = (m02 + m20) / s
    elseif m11 > m22 then
        local s = math.sqrt(1 + m11 - m00 - m22) * 2
        w = (m02 - m20) / s
        x = (m01 + m10) / s
        y = 0.25 * s
        z = (m12 + m21) / s
    else
        local s = math.sqrt(1 + m22 - m00 - m11) * 2
        w = (m10 - m01) / s
        x = (m02 + m20) / s
        y = (m12 + m21) / s
        z = 0.25 * s
    end
    return x, y, z, w
end

local function matrix_from_quat(x, y, z, w)
    local xx, yy, zz = x * x, y * y, z * z
    local xy, xz, yz = x * y, x * z, y * z
    local wx, wy, wz = w * x, w * y, w * z
    return 1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy),
        2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx),
        2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy)
end

function CFrame.new(...)
    local args = table.pack(...)
    local count = args.n
    if count == 0 then return cf_identity() end
    if count == 1 and type(args[1]) == "table" then
        local p = args[1]
        return cf_new(p.X, p.Y, p.Z, 1, 0, 0, 0, 1, 0, 0, 0, 1)
    end
    if count == 2 and type(args[1]) == "table" and type(args[2]) == "table" then
        return CFrame.lookAt(args[1], args[2])
    end
    if count == 3 and type(args[1]) == "number" then
        return cf_new(args[1], args[2], args[3], 1, 0, 0, 0, 1, 0, 0, 0, 1)
    end
    if count == 12 then
        return cf_new(args[1], args[2], args[3], args[4], args[5], args[6], args[7], args[8],
                      args[9], args[10], args[11], args[12])
    end
    return cf_identity()
end

CFrame.identity = cf_identity()

function CFrame.lookAt(at, target, up)
    up = up or v3(0, 1, 0)
    local forward = target - at
    local length = forward.Magnitude
    if length == 0 then return cf_new(at.X, at.Y, at.Z, 1, 0, 0, 0, 1, 0, 0, 0, 1) end
    forward = forward / length
    local right = forward:Cross(up)
    if right.Magnitude < 1e-6 then
        right = forward:Cross(v3(0, 0, 1))
        if right.Magnitude < 1e-6 then right = v3(1, 0, 0) end
    end
    right = right.Unit
    local up2 = right:Cross(forward).Unit
    local back = -forward
    return cf_new(at.X, at.Y, at.Z,
                  right.X, up2.X, back.X,
                  right.Y, up2.Y, back.Y,
                  right.Z, up2.Z, back.Z)
end

function CFrame.lookAlong(at, direction, up)
    return CFrame.lookAt(at, at + direction, up)
end

function CFrame.fromMatrix(position, vx, vy, vz)
    vz = vz or vx:Cross(vy)
    return cf_new(position.X, position.Y, position.Z,
                  vx.X, vy.X, vz.X,
                  vx.Y, vy.Y, vz.Y,
                  vx.Z, vy.Z, vz.Z)
end

function CFrame.fromAxisAngle(axis, angle)
    local u = axis.Unit
    local c = math.cos(angle)
    local s = math.sin(angle)
    local t = 1 - c
    local x, y, z = u.X, u.Y, u.Z
    return cf_new(0, 0, 0,
                  t * x * x + c, t * x * y - s * z, t * x * z + s * y,
                  t * x * y + s * z, t * y * y + c, t * y * z - s * x,
                  t * x * z - s * y, t * y * z + s * x, t * z * z + c)
end

function CFrame.fromEulerAnglesXYZ(rx, ry, rz)
    local cx, sx = math.cos(rx), math.sin(rx)
    local cy, sy = math.cos(ry), math.sin(ry)
    local cz, sz = math.cos(rz), math.sin(rz)
    local a00, a01, a02 = cy, 0, sy
    local a10, a11, a12 = sx * sy, cx, -sx * cy
    local a20, a21, a22 = -cx * sy, sx, cx * cy
    return cf_new(0, 0, 0,
                  a00 * cz + a01 * sz, -a00 * sz + a01 * cz, a02,
                  a10 * cz + a11 * sz, -a10 * sz + a11 * cz, a12,
                  a20 * cz + a21 * sz, -a20 * sz + a21 * cz, a22)
end

function CFrame.fromEulerAnglesYXZ(rx, ry, rz)
    local cx, sx = math.cos(rx), math.sin(rx)
    local cy, sy = math.cos(ry), math.sin(ry)
    local cz, sz = math.cos(rz), math.sin(rz)
    local a00, a01, a02 = cy, sy * sx, sy * cx
    local a10, a11, a12 = 0, cx, -sx
    local a20, a21, a22 = -sy, cy * sx, cy * cx
    return cf_new(0, 0, 0,
                  a00 * cz + a01 * sz, -a00 * sz + a01 * cz, a02,
                  a10 * cz + a11 * sz, -a10 * sz + a11 * cz, a12,
                  a20 * cz + a21 * sz, -a20 * sz + a21 * cz, a22)
end

CFrame.fromEulerAngles = CFrame.fromEulerAnglesXYZ
CFrame.Angles = CFrame.fromEulerAnglesXYZ

CF.__type = "CFrame"
CF.__index = function(self, key)
    if key == "Position" or key == "p" then return v3(self.X, self.Y, self.Z) end
    if key == "Rotation" then return cf_rotation_only(self) end
    if key == "LookVector" then return v3(-self.R02, -self.R12, -self.R22) end
    if key == "RightVector" or key == "XVector" then return v3(self.R00, self.R10, self.R20) end
    if key == "UpVector" or key == "YVector" then return v3(self.R01, self.R11, self.R21) end
    if key == "ZVector" then return v3(self.R02, self.R12, self.R22) end
    return cfmethods[key]
end

function cfmethods:Inverse() return cf_inverse(self) end

function cfmethods:Lerp(other, alpha)
    local x = self.X + (other.X - self.X) * alpha
    local y = self.Y + (other.Y - self.Y) * alpha
    local z = self.Z + (other.Z - self.Z) * alpha
    local x1, y1, z1, w1 = quat_from_matrix(self)
    local x2, y2, z2, w2 = quat_from_matrix(other)
    local dot = x1 * x2 + y1 * y2 + z1 * z2 + w1 * w2
    if dot < 0 then
        x2, y2, z2, w2, dot = -x2, -y2, -z2, -w2, -dot
    end
    local qx, qy, qz, qw
    if dot > 0.9995 then
        qx, qy, qz, qw = x1 + (x2 - x1) * alpha, y1 + (y2 - y1) * alpha,
            z1 + (z2 - z1) * alpha, w1 + (w2 - w1) * alpha
        local length = math.sqrt(qx * qx + qy * qy + qz * qz + qw * qw)
        qx, qy, qz, qw = qx / length, qy / length, qz / length, qw / length
    else
        local theta = math.acos(clamp(dot, -1, 1))
        local sinTheta = math.sin(theta)
        local a = math.sin((1 - alpha) * theta) / sinTheta
        local b = math.sin(alpha * theta) / sinTheta
        qx, qy, qz, qw = x1 * a + x2 * b, y1 * a + y2 * b, z1 * a + z2 * b, w1 * a + w2 * b
    end
    local r00, r01, r02, r10, r11, r12, r20, r21, r22 = matrix_from_quat(qx, qy, qz, qw)
    return cf_new(x, y, z, r00, r01, r02, r10, r11, r12, r20, r21, r22)
end

function cfmethods:ToEulerAnglesXYZ()
    local sb = clamp(self.R02, -1, 1)
    local b = math.asin(sb)
    local a, c
    if math.abs(sb) < 0.999999 then
        a = math.atan2(-self.R12, self.R22)
        c = math.atan2(-self.R01, self.R00)
    else
        a = math.atan2(self.R21, self.R11)
        c = 0
    end
    return a, b, c
end

function cfmethods:ToEulerAnglesYXZ()
    local sa = clamp(-self.R12, -1, 1)
    local a = math.asin(sa)
    local b, c
    if math.abs(sa) < 0.999999 then
        b = math.atan2(self.R02, self.R22)
        c = math.atan2(self.R10, self.R11)
    else
        b = 0
        c = math.atan2(-self.R01, self.R00)
    end
    return a, b, c
end

function cfmethods:GetComponents()
    return self.X, self.Y, self.Z,
        self.R00, self.R01, self.R02,
        self.R10, self.R11, self.R12,
        self.R20, self.R21, self.R22
end

function cfmethods:Orthonormalize()
    local right = v3(self.R00, self.R10, self.R20).Unit
    local up = v3(self.R01, self.R11, self.R21)
    local up2 = (up - right * up:Dot(right)).Unit
    local back = right:Cross(up2)
    return cf_new(self.X, self.Y, self.Z,
                  right.X, up2.X, back.X,
                  right.Y, up2.Y, back.Y,
                  right.Z, up2.Z, back.Z)
end

function cfmethods:ToObjectSpace(other) return cf_inverse(self) * other end
function cfmethods:ToWorldSpace(other) return cf_compose(self, other) end
function cfmethods:PointToObjectSpace(point) return cf_inverse(self) * point end
function cfmethods:PointToWorldSpace(point) return self * point end
function cfmethods:VectorToObjectSpace(vector) return cf_rot_apply(cf_inverse(self), vector) end
function cfmethods:VectorToWorldSpace(vector) return cf_rot_apply(self, vector) end

CF.__mul = function(a, b)
    local kind = getmetatable(b)
    if kind == CF then return cf_compose(a, b) end
    if kind == V3 then return cf_rot_apply(a, b) + v3(a.X, a.Y, a.Z) end
    return nil
end
CF.__add = function(a, b) return cf_new(a.X + b.X, a.Y + b.Y, a.Z + b.Z, a.R00, a.R01, a.R02, a.R10, a.R11, a.R12, a.R20, a.R21, a.R22) end
CF.__sub = function(a, b) return cf_new(a.X - b.X, a.Y - b.Y, a.Z - b.Z, a.R00, a.R01, a.R02, a.R10, a.R11, a.R12, a.R20, a.R21, a.R22) end
CF.__eq = function(a, b)
    return a.X == b.X and a.Y == b.Y and a.Z == b.Z and a.R00 == b.R00 and a.R01 == b.R01
        and a.R02 == b.R02 and a.R10 == b.R10 and a.R11 == b.R11 and a.R12 == b.R12
        and a.R20 == b.R20 and a.R21 == b.R21 and a.R22 == b.R22
end
CF.__tostring = function(a)
    return numstr(a.X) .. ", " .. numstr(a.Y) .. ", " .. numstr(a.Z) .. ", " .. numstr(a.R00)
        .. ", " .. numstr(a.R01) .. ", " .. numstr(a.R02) .. ", " .. numstr(a.R10) .. ", "
        .. numstr(a.R11) .. ", " .. numstr(a.R12) .. ", " .. numstr(a.R20) .. ", "
        .. numstr(a.R21) .. ", " .. numstr(a.R22)
end

-- TweenInfo, NumberRange, sequences, Ray, Region3, Rect, Random ----------

TweenInfo = {}
do
    local TI = {}
    function TweenInfo.new(time, style, direction, repeatCount, reverses, delayTime)
        return setmetatable({
            Time = tonumber(time) or 1,
            EasingStyle = style or Enum.EasingStyle.Quad,
            EasingDirection = direction or Enum.EasingDirection.Out,
            RepeatCount = tonumber(repeatCount) or 0,
            Reverses = reverses == true,
            DelayTime = tonumber(delayTime) or 0,
        }, TI)
    end
    TI.__type = "TweenInfo"
    TI.__eq = function(a, b)
        return a.Time == b.Time and a.EasingStyle == b.EasingStyle
            and a.EasingDirection == b.EasingDirection and a.RepeatCount == b.RepeatCount
            and a.Reverses == b.Reverses and a.DelayTime == b.DelayTime
    end
    TI.__tostring = function(a)
        return numstr(a.Time) .. ", " .. tostring(a.EasingStyle) .. ", "
            .. tostring(a.EasingDirection) .. ", " .. numstr(a.RepeatCount) .. ", "
            .. tostring(a.Reverses) .. ", " .. numstr(a.DelayTime)
    end
end

NumberRange = {}
do
    local NR = {}
    function NumberRange.new(min, max)
        if max == nil then max = min end
        return setmetatable({ Min = tonumber(min) or 0, Max = tonumber(max) or 0 }, NR)
    end
    NR.__type = "NumberRange"
    NR.__eq = function(a, b) return a.Min == b.Min and a.Max == b.Max end
    NR.__tostring = function(a) return numstr(a.Min) .. ", " .. numstr(a.Max) end
end

NumberSequenceKeypoint = {}
do
    local NK = {}
    function NumberSequenceKeypoint.new(time, value, envelope)
        return setmetatable({
            Time = tonumber(time) or 0,
            Value = tonumber(value) or 0,
            Envelope = tonumber(envelope) or 0,
        }, NK)
    end
    NK.__type = "NumberSequenceKeypoint"
    NK.__eq = function(a, b)
        return a.Time == b.Time and a.Value == b.Value and a.Envelope == b.Envelope
    end
    NK.__tostring = function(a)
        return numstr(a.Time) .. ", " .. numstr(a.Value) .. ", " .. numstr(a.Envelope)
    end
end

NumberSequence = {}
do
    local NS = {}
    function NumberSequence.new(...)
        local args = table.pack(...)
        local keypoints = {}
        if args.n == 1 and type(args[1]) == "number" then
            keypoints = { NumberSequenceKeypoint.new(0, args[1]),
                          NumberSequenceKeypoint.new(1, args[1]) }
        elseif args.n == 1 and type(args[1]) == "table" and getmetatable(args[1]) == getmetatable(NumberSequenceKeypoint.new(0, 0)) then
            keypoints = { args[1] }
        else
            for index = 1, args.n do
                if getmetatable(args[index]) == getmetatable(NumberSequenceKeypoint.new(0, 0)) then
                    table.insert(keypoints, args[index])
                end
            end
        end
        return setmetatable({ Keypoints = keypoints }, NS)
    end
    NS.__type = "NumberSequence"
    NS.__eq = function(a, b)
        if #a.Keypoints ~= #b.Keypoints then return false end
        for index = 1, #a.Keypoints do
            if a.Keypoints[index] ~= b.Keypoints[index] then return false end
        end
        return true
    end
    NS.__tostring = function(a)
        local parts = {}
        for _, point in ipairs(a.Keypoints) do table.insert(parts, tostring(point)) end
        return table.concat(parts, ", ")
    end
end

ColorSequenceKeypoint = {}
do
    local CK = {}
    function ColorSequenceKeypoint.new(time, color)
        return setmetatable({ Time = tonumber(time) or 0, Value = color or Color3.new() }, CK)
    end
    CK.__type = "ColorSequenceKeypoint"
    CK.__eq = function(a, b) return a.Time == b.Time and a.Value == b.Value end
    CK.__tostring = function(a) return numstr(a.Time) .. ", " .. tostring(a.Value) end
end

ColorSequence = {}
do
    local CS = {}
    local function is_keypoint(value)
        return type(value) == "table" and getmetatable(value) == getmetatable(ColorSequenceKeypoint.new(0, Color3.new()))
    end
    function ColorSequence.new(...)
        local args = table.pack(...)
        local keypoints = {}
        if args.n == 1 and is_keypoint(args[1]) then
            keypoints = { args[1] }
        elseif args.n == 1 and type(args[1]) == "table" and getmetatable(args[1]) == C3 then
            keypoints = { ColorSequenceKeypoint.new(0, args[1]),
                          ColorSequenceKeypoint.new(1, args[1]) }
        elseif args.n == 2 and getmetatable(args[1]) == C3 and getmetatable(args[2]) == C3 then
            keypoints = { ColorSequenceKeypoint.new(0, args[1]),
                          ColorSequenceKeypoint.new(1, args[2]) }
        else
            for index = 1, args.n do
                if is_keypoint(args[index]) then table.insert(keypoints, args[index]) end
            end
        end
        return setmetatable({ Keypoints = keypoints }, CS)
    end
    CS.__type = "ColorSequence"
    CS.__eq = function(a, b)
        if #a.Keypoints ~= #b.Keypoints then return false end
        for index = 1, #a.Keypoints do
            if a.Keypoints[index] ~= b.Keypoints[index] then return false end
        end
        return true
    end
    CS.__tostring = function(a)
        local parts = {}
        for _, point in ipairs(a.Keypoints) do table.insert(parts, tostring(point)) end
        return table.concat(parts, ", ")
    end
end

Ray = {}
do
    local RY = {}
    function Ray.new(origin, direction)
        return setmetatable({ Origin = origin or v3(0, 0, 0), Direction = direction or v3(0, 0, -1) }, RY)
    end
    RY.__type = "Ray"
    RY.__index = function(self, key)
        if key == "Unit" then return rawget(self, "Direction").Unit end
        return rawget(RY, key)
    end
    RY.__eq = function(a, b)
        return a.Origin == b.Origin and a.Direction == b.Direction
    end
    RY.__tostring = function(a) return tostring(a.Origin) .. ", " .. tostring(a.Direction) end
    RY.ClosestPoint = function(self, point)
        local direction = self.Unit
        local distance = (point - self.Origin):Dot(direction)
        return self.Origin + direction * distance
    end
    RY.Distance = function(self, point)
        return (self:ClosestPoint(point) - point).Magnitude
    end
end

Region3 = {}
do
    local R3 = {}
    function Region3.new(min, max)
        local center = (min + max) * 0.5
        local size = max - min
        return setmetatable({ CFrame = CFrame.new(center), Size = size }, R3)
    end
    R3.__type = "Region3"
    R3.__eq = function(a, b) return a.CFrame == b.CFrame and a.Size == b.Size end
    R3.__tostring = function(a) return tostring(a.CFrame) .. ", " .. tostring(a.Size) end
    R3.ExpandToGrid = function(self, resolution)
        local half = self.Size * 0.5
        local center = self.CFrame.Position
        local function snap(value)
            return math.floor(value / resolution) * resolution
        end
        local minSnap = v3(snap(center.X - half.X), snap(center.Y - half.Y), snap(center.Z - half.Z))
        local maxSnap = v3(snap(center.X + half.X + resolution), snap(center.Y + half.Y + resolution), snap(center.Z + half.Z + resolution))
        return Region3.new(minSnap, maxSnap)
    end
end

Rect = {}
do
    local RC = {}
    function Rect.new(a, b, c, d)
        local minX, minY, maxX, maxY
        if type(a) == "table" and type(b) == "table" then
            minX, minY, maxX, maxY = a.X, a.Y, b.X, b.Y
        else
            minX, minY, maxX, maxY = a or 0, b or 0, c or 0, d or 0
        end
        return setmetatable({ Min = v2(minX, minY), Max = v2(maxX, maxY), Width = maxX - minX, Height = maxY - minY }, RC)
    end
    RC.__type = "Rect"
    RC.__eq = function(x, y) return x.Min == y.Min and x.Max == y.Max end
    RC.__tostring = function(a) return tostring(a.Min) .. ", " .. tostring(a.Max) end
end

Random = {}
do
    local RNG = {}
    local function next_value(self)
        local state = rawget(self, "_state")
        state = (state * 1103515245 + 12345) % 2147483648
        rawset(self, "_state", state)
        return state / 2147483648
    end
    function Random.new(seed)
        local state = math.floor(math.abs(tonumber(seed) or os.time())) % 2147483647
        if state == 0 then state = 1 end
        return setmetatable({ _state = state }, RNG)
    end
    RNG.__type = "Random"
    RNG.__index = RNG
    function RNG:NextNumber(min, max)
        local value = next_value(self)
        if min == nil then return value end
        if max == nil then return value * min end
        return min + value * (max - min)
    end
    function RNG:NextInteger(min, max)
        local low = math.floor(tonumber(min) or 1)
        local high = math.floor(tonumber(max) or low)
        if high < low then low, high = high, low end
        return low + math.floor(next_value(self) * (high - low + 1))
    end
    function RNG:NextUnitVector()
        local z = self:NextNumber(-1, 1)
        local angle = self:NextNumber(0, 2 * math.pi)
        local radius = math.sqrt(math.max(0, 1 - z * z))
        return v3(radius * math.cos(angle), radius * math.sin(angle), z)
    end
    function RNG:NextUnitVector2()
        local angle = self:NextNumber(0, 2 * math.pi)
        return v2(math.cos(angle), math.sin(angle))
    end
    function RNG:Shuffle(list)
        for index = #list, 2, -1 do
            local swap = self:NextInteger(1, index)
            list[index], list[swap] = list[swap], list[index]
        end
    end
    function RNG:Clone() return setmetatable({ _state = rawget(self, "_state") }, RNG) end
end

PhysicalProperties = {}
do
    local PP = {}
    function PhysicalProperties.new(a, b, c, d, e)
        local density, friction, elasticity, frictionWeight, elasticityWeight
        if type(a) == "table" and a.Name ~= nil and b == nil then
            density, friction, elasticity, frictionWeight, elasticityWeight = 0.7, 0.3, 0.5, 1, 1
        else
            density = tonumber(a) or 0.7
            friction = tonumber(b) or 0.3
            elasticity = tonumber(c) or 0.5
            frictionWeight = tonumber(d) or 1
            elasticityWeight = tonumber(e) or 1
        end
        return setmetatable({
            Density = density, Friction = friction, Elasticity = elasticity,
            FrictionWeight = frictionWeight, ElasticityWeight = elasticityWeight,
        }, PP)
    end
    PP.__type = "PhysicalProperties"
    PP.__eq = function(x, y)
        return x.Density == y.Density and x.Friction == y.Friction and x.Elasticity == y.Elasticity
            and x.FrictionWeight == y.FrictionWeight and x.ElasticityWeight == y.ElasticityWeight
    end
    PP.__tostring = function(a)
        return numstr(a.Density) .. ", " .. numstr(a.Friction) .. ", " .. numstr(a.Elasticity)
    end
end

Font = {}
do
    local FN = {}
    function Font.new(family, weight, style)
        return setmetatable({
            Family = tostring(family or "rbxasset://fonts/families/SourceSansPro.json"),
            Weight = weight or Enum.FontWeight.Regular,
            Style = style or Enum.FontStyle.Normal,
        }, FN)
    end
    function Font.fromEnum(font)
        return Font.new("rbxasset://fonts/families/SourceSansPro.json", Enum.FontWeight.Regular, Enum.FontStyle.Normal)
    end
    function Font.fromName(name, weight, style)
        return Font.new("rbxasset://fonts/families/" .. tostring(name) .. ".json", weight, style)
    end
    function Font.fromId(id, weight, style)
        return Font.new(tostring(id), weight, style)
    end
    FN.__type = "Font"
    FN.__eq = function(x, y) return x.Family == y.Family and x.Weight == y.Weight and x.Style == y.Style end
    FN.__tostring = function(a) return tostring(a.Family) .. ", " .. tostring(a.Weight) .. ", " .. tostring(a.Style) end
end

Axes = {}
do
    local AX = {}
    function Axes.new(x, y, z)
        return setmetatable({ X = x == true or x == "X", Y = y == true or y == "Y", Z = z == true or z == "Z" }, AX)
    end
    AX.__type = "Axes"
    AX.__eq = function(a, b) return a.X == b.X and a.Y == b.Y and a.Z == b.Z end
    AX.__tostring = function(a) return tostring(a.X) .. ", " .. tostring(a.Y) .. ", " .. tostring(a.Z) end
end

Faces = {}
do
    local FC = {}
    function Faces.new(right, top, back, left, bottom, front)
        return setmetatable({
            Right = right == true, Top = top == true, Back = back == true,
            Left = left == true, Bottom = bottom == true, Front = front == true,
        }, FC)
    end
    FC.__type = "Faces"
    FC.__eq = function(a, b)
        return a.Right == b.Right and a.Top == b.Top and a.Back == b.Back
            and a.Left == b.Left and a.Bottom == b.Bottom and a.Front == b.Front
    end
    FC.__tostring = function(a) return tostring(a.Right) .. ", " .. tostring(a.Top) .. ", " .. tostring(a.Back) end
end

Vector3int16 = {}
do
    local I3 = {}
    local function i3(x, y, z) return setmetatable({ X = x, Y = y, Z = z }, I3) end
    function Vector3int16.new(x, y, z)
        return i3(math.floor(tonumber(x) or 0), math.floor(tonumber(y) or 0), math.floor(tonumber(z) or 0))
    end
    I3.__type = "Vector3int16"
    I3.__eq = function(a, b) return a.X == b.X and a.Y == b.Y and a.Z == b.Z end
    I3.__tostring = function(a) return numstr(a.X) .. ", " .. numstr(a.Y) .. ", " .. numstr(a.Z) end
end

Vector2int16 = {}
do
    local I2 = {}
    local function i2(x, y) return setmetatable({ X = x, Y = y }, I2) end
    function Vector2int16.new(x, y)
        return i2(math.floor(tonumber(x) or 0), math.floor(tonumber(y) or 0))
    end
    I2.__type = "Vector2int16"
    I2.__eq = function(a, b) return a.X == b.X and a.Y == b.Y end
    I2.__tostring = function(a) return numstr(a.X) .. ", " .. numstr(a.Y) end
end

-- typeof returns the Roblox type name for the datatypes above and for
-- instances, and the plain Lua type for everything else.
do
    local plainTypeof = typeof
    function typeof(value)
        if type(value) == "table" then
            local mt = getmetatable(value)
            if type(mt) == "table" and mt.__type ~= nil then return mt.__type end
        end
        return plainTypeof(value)
    end
end

)CAELUA";

} // namespace cae
