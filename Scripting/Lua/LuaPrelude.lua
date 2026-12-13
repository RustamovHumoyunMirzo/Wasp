-- SPDX-License-Identifier: GPL-3.0-or-later
-- SPDX-FileCopyrightText: 2026 The Wasp Authors
--
-- Value types of the Wasp Lua binding, run once per Lua state before any
-- script (embedded into the plugin at build time). Receives the `wasp` table.
-- Vectors, quaternions and colors are plain tables with a metatable, so
-- scripts may also pass {x=1, y=2, z=3} or {1, 2, 3} where an engine field
-- expects a vec3.
local wasp = ...
local sqrt, sin, cos, type, setmetatable, getmetatable, format =
    math.sqrt, math.sin, math.cos, type, setmetatable, getmetatable, string.format

local function vectorType(name, keys)
    local mt = { __name = name }
    mt.__index = mt
    local n = #keys
    local function new(...)
        local args, v = { ... }, {}
        for i = 1, n do v[keys[i]] = args[i] or 0 end
        return setmetatable(v, mt)
    end
    local function binary(op)
        return function(a, b)
            local v = {}
            if type(a) == "number" then
                for i = 1, n do local k = keys[i]; v[k] = op(a, b[k]) end
            elseif type(b) == "number" then
                for i = 1, n do local k = keys[i]; v[k] = op(a[k], b) end
            else
                for i = 1, n do local k = keys[i]; v[k] = op(a[k], b[k]) end
            end
            return setmetatable(v, mt)
        end
    end
    mt.__add = binary(function(x, y) return x + y end)
    mt.__sub = binary(function(x, y) return x - y end)
    mt.__mul = binary(function(x, y) return x * y end)
    mt.__div = binary(function(x, y) return x / y end)
    function mt.__unm(a)
        local v = {}
        for i = 1, n do local k = keys[i]; v[k] = -a[k] end
        return setmetatable(v, mt)
    end
    function mt.__eq(a, b)
        for i = 1, n do local k = keys[i]; if a[k] ~= b[k] then return false end end
        return true
    end
    function mt.__tostring(a)
        local parts = {}
        for i = 1, n do parts[i] = format("%g", a[keys[i]]) end
        return name .. "(" .. table.concat(parts, ", ") .. ")"
    end
    function mt.dot(a, b)
        local s = 0
        for i = 1, n do local k = keys[i]; s = s + a[k] * b[k] end
        return s
    end
    function mt.length(a) return sqrt(mt.dot(a, a)) end
    function mt.normalized(a)
        local len = mt.length(a)
        return len > 0 and a / len or new()
    end
    function mt.lerp(a, b, t) return a + (b - a) * t end
    function mt.copy(a)
        local v = {}
        for i = 1, n do local k = keys[i]; v[k] = a[k] end
        return setmetatable(v, mt)
    end
    return mt, new
end

local Vec2, vec2 = vectorType("vec2", { "x", "y" })
local Vec3, vec3 = vectorType("vec3", { "x", "y", "z" })
local Vec4, vec4 = vectorType("vec4", { "x", "y", "z", "w" })
local Color, color = vectorType("color", { "r", "g", "b", "a" })
function Vec3.cross(a, b)
    return vec3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x)
end
wasp.vec2, wasp.vec3, wasp.vec4 = vec2, vec3, vec4
function wasp.color(r, g, b, a) return color(r, g, b, a or 1) end

-- Quaternions (x, y, z, w): q1 * q2 applies q2 first; q * vec3 rotates.
local Quat = { __name = "quat" }
Quat.__index = Quat
local function quat(x, y, z, w) return setmetatable({ x = x or 0, y = y or 0, z = z or 0, w = w or 1 }, Quat) end
function Quat.__mul(a, b)
    if getmetatable(b) == Quat then
        return quat(a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
                    a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
                    a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
                    a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z)
    end
    -- v' = v + 2w(u x v) + 2(u x (u x v)), u = (x, y, z)
    local u = vec3(a.x, a.y, a.z)
    local v = vec3(b.x, b.y, b.z)
    local t = u:cross(v) * 2
    return v + t * a.w + u:cross(t)
end
function Quat.__eq(a, b) return a.x == b.x and a.y == b.y and a.z == b.z and a.w == b.w end
function Quat.__tostring(q) return format("quat(%g, %g, %g, %g)", q.x, q.y, q.z, q.w) end
function Quat.conjugate(q) return quat(-q.x, -q.y, -q.z, q.w) end
function Quat.normalized(q)
    local len = sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w)
    return len > 0 and quat(q.x / len, q.y / len, q.z / len, q.w / len) or quat()
end
function Quat.copy(q) return quat(q.x, q.y, q.z, q.w) end
wasp.quat = quat
-- Rotation of 'radians' around 'axis' (any length).
function wasp.quatAxisAngle(axis, radians)
    local a = vec3(axis.x or axis[1], axis.y or axis[2], axis.z or axis[3]):normalized()
    local s = sin(radians * 0.5)
    return quat(a.x * s, a.y * s, a.z * s, cos(radians * 0.5))
end
-- Euler angles in radians, applied X first, then Y, then Z.
function wasp.quatEuler(x, y, z)
    return wasp.quatAxisAngle(vec3(0, 0, 1), z) * wasp.quatAxisAngle(vec3(0, 1, 0), y) *
           wasp.quatAxisAngle(vec3(1, 0, 0), x)
end

-- Metatables the binding attaches to values coming from the engine.
return Vec2, Vec3, Vec4, Quat, Color
