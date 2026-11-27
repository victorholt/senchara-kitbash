-- kit_math.lua -- KitMath: the vector, rotation and hash helpers kitbash geometry needs (plain {x,y,z} tables).
-- Rotations are Euler degrees in Godot's default YXZ order (R = Ry * Rx * Rz), so a kit's `rot` means what the
-- Godot inspector would mean.
local M = {}

function M.v(x, y, z) return { x = x, y = y, z = z } end
function M.add(a, b) return { x = a.x + b.x, y = a.y + b.y, z = a.z + b.z } end
function M.sub(a, b) return { x = a.x - b.x, y = a.y - b.y, z = a.z - b.z } end
function M.scale(a, s) return { x = a.x * s, y = a.y * s, z = a.z * s } end
function M.dot(a, b) return a.x * b.x + a.y * b.y + a.z * b.z end
function M.cross(a, b) return { x = a.y * b.z - a.z * b.y, y = a.z * b.x - a.x * b.z, z = a.x * b.y - a.y * b.x } end
function M.len(a) return math.sqrt(M.dot(a, a)) end
function M.norm(a)
    local l = M.len(a)
    if l < 1e-12 then return { x = 0, y = 0, z = 0 } end
    return M.scale(a, 1 / l)
end

function M.mul3(a, b)
    local r = {}
    for i = 1, 3 do
        r[i] = {}
        for j = 1, 3 do r[i][j] = a[i][1] * b[1][j] + a[i][2] * b[2][j] + a[i][3] * b[3][j] end
    end
    return r
end

function M.basis(rot)
    local rx, ry, rz = math.rad(rot[1] or 0), math.rad(rot[2] or 0), math.rad(rot[3] or 0)
    local cx, sx, cy, sy, cz, sz = math.cos(rx), math.sin(rx), math.cos(ry), math.sin(ry), math.cos(rz), math.sin(rz)
    local Rx = { { 1, 0, 0 }, { 0, cx, -sx }, { 0, sx, cx } }
    local Ry = { { cy, 0, sy }, { 0, 1, 0 }, { -sy, 0, cy } }
    local Rz = { { cz, -sz, 0 }, { sz, cz, 0 }, { 0, 0, 1 } }
    return M.mul3(M.mul3(Ry, Rx), Rz)
end

local function apply(b, p)
    return { x = b[1][1] * p.x + b[1][2] * p.y + b[1][3] * p.z,
             y = b[2][1] * p.x + b[2][2] * p.y + b[2][3] * p.z,
             z = b[3][1] * p.x + b[3][2] * p.y + b[3][3] * p.z }
end

function M.identity() return { basis = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, origin = M.v(0, 0, 0) } end
-- child = parent * local(at, rot)
function M.compose(parent, at, rot)
    return { basis = M.mul3(parent.basis, M.basis(rot or { 0, 0, 0 })),
             origin = M.add(parent.origin, apply(parent.basis, M.v(at[1] or 0, at[2] or 0, at[3] or 0))) }
end
function M.xform(t, p) return M.add(t.origin, apply(t.basis, p)) end

-- Deterministic hash of three integers (callers pass math.floor results) to [0,1). Lua 5.5 integer ops.
function M.hash3(a, b, c)
    local h = (math.tointeger(a) * 73856093) ~ (math.tointeger(b) * 19349663) ~ (math.tointeger(c) * 83492791)
    h = (h ~ (h >> 13)) * 1274126177
    h = h ~ (h >> 16)
    return (h & 0xFFFFFF) / 0x1000000
end

return M
