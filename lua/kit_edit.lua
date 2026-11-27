-- kit_edit.lua -- KitEdit: the kit edit operations (docs/modding/kitbash.md "Editing ops (KitEdit)"). The API the
-- Duskwind editor and the S1c CLI/MCP use: each takes a kit def and returns a NEW def (the input is never mutated) or
-- nil, { { path, message } }. Ops check their own arguments; the whole kit is gated by KitBash.validate where it is
-- committed (EditorDocument.apply). Pure Lua. Rotations are YXZ Euler degrees (KitMath).
local E = {}
local AXES = { x = 1, y = 2, z = 3 }
local FACING = { ['+x'] = { 1, 0, 0 }, ['-x'] = { -1, 0, 0 }, ['+y'] = { 0, 1, 0 }, ['-y'] = { 0, -1, 0 },
                 ['+z'] = { 0, 0, 1 }, ['-z'] = { 0, 0, -1 } }

local function fail(path, message) return nil, { { path = path, message = message } } end

-- A deep copy keeping JSON array/object marks, so a JsonCanonical document still encodes.
local function copy(v)
    local J = rawget(_G, 'JsonCanonical')
    if type(v) ~= 'table' or (J and v == J.NULL) then return v end
    local out = {}
    for k, x in pairs(v) do out[k] = copy(x) end
    return setmetatable(out, getmetatable(v))
end
E.copy = copy

-- Float noise (89.99999999999999, -0) becomes the value it means; a real fraction is kept exactly. The numeric
-- subtype follows `old` (the component it replaces): an integral float stays a float (`2.0`), else a whole number
-- becomes an integer — JsonCanonical encodes `2` and `2.0` differently, so a no-op edit must not flip it.
local function clean(v, old)
    local r = math.floor(v * 1e6 + 0.5) / 1e6
    if math.abs(v - r) < 1e-10 then v = r end
    if v == 0 then v = 0 end
    if math.type(old) == 'float' then return v + 0.0 end
    return math.tointeger(v) or v
end
E.clean = clean
local function vec(t, old)
    old = old or {}
    return { clean(t[1], old[1]), clean(t[2], old[2]), clean(t[3], old[3]) }
end
local function v3(t) return KitMath.v(t[1] or 0, t[2] or 0, t[3] or 0) end

local function find(kit, id)
    for i, p in ipairs(type(kit) == 'table' and type(kit.parts) == 'table' and kit.parts or {}) do
        if type(p) == 'table' and p.id == id then return i, p end
    end
end

-- -> new kit, index, part (the copy's), or nil, errors.
local function edit(kit, id)
    local i = find(kit, id)
    if not i then return fail('parts', 'no part ' .. tostring(id)) end
    local new = copy(kit)
    return new, i, new.parts[i]
end

local function check_vec(v, path)
    local errors = {}
    KitSchema.check_value({ type = 'vec3' }, v, path, errors)
    return #errors == 0, errors
end

-- The part re-checked in place (KitBash.check_part): positioned errors, or the kit.
local function checked(new, i, ids)
    local errors = {}
    KitBash.check_part(new.parts[i], 'parts[' .. i .. ']', errors, ids or {})
    if #errors > 0 then return nil, errors end
    return new
end

-- `base`, `base_2`, `base_3`…: unused by any part, base or variant `add`.
function E.unique_id(kit, base)
    local used = {}
    for _, p in ipairs(kit.parts or {}) do used[p.id] = true end
    for _, v in pairs(type(kit.variants) == 'table' and kit.variants or {}) do
        for _, p in ipairs(type(v) == 'table' and type(v.add) == 'table' and v.add or {}) do used[p.id] = true end
    end
    if not used[base] then return base end
    local n = 2
    while used[base .. '_' .. n] do n = n + 1 end
    return base .. '_' .. n
end
local function stem(id) return (tostring(id):gsub('_%d+$', '')) end

-- Euler YXZ degrees of a rotation basis (Godot's Basis.get_euler(EULER_ORDER_YXZ)).
function E.euler(b)
    local x, y, z
    local m = b[2][3]
    if m >= 1 - 1e-12 then x, y, z = -math.pi / 2, -math.atan(b[1][2], b[1][1]), 0
    elseif m <= -1 + 1e-12 then x, y, z = math.pi / 2, math.atan(b[1][2], b[1][1]), 0
    else x, y, z = math.asin(-m), math.atan(b[1][3], b[3][3]), math.atan(b[2][1], b[2][2]) end
    return vec({ math.deg(x), math.deg(y), math.deg(z) })
end

local function apply(b, p) -- basis * {x,y,z}
    return KitMath.v(b[1][1] * p.x + b[1][2] * p.y + b[1][3] * p.z, b[2][1] * p.x + b[2][2] * p.y + b[2][3] * p.z,
        b[3][1] * p.x + b[3][2] * p.y + b[3][3] * p.z)
end

--- spec = { piece | primitive | generator, params?, at?, rot?, material?, id? } -> kit, new id
function E.add_part(kit, spec)
    if type(spec) ~= 'table' then return fail('spec', 'expected an object') end
    if type(kit) ~= 'table' or type(kit.parts) ~= 'table' then return fail('parts', 'expected a list') end
    local part, kind = copy(spec), spec.piece or spec.primitive or spec.generator
    part.id = E.unique_id(kit, spec.id or tostring(kind):match(':([%w_]+)$') or 'part')
    local new = copy(kit)
    new.parts[#new.parts + 1] = part
    local res, errors = checked(new, #new.parts)
    if not res then return nil, errors end
    return res, part.id
end

--- old_at (optional): the value whose numeric subtypes the result keeps (default: the part's current `at`). A caller
--- that nudges away and back passes the value it started from, so a whole number comes back as it was written.
function E.move(kit, id, delta, old_at)
    local ok, errors = check_vec(delta, 'delta')
    if not ok then return nil, errors end
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    local at = p.at or { 0, 0, 0 }
    p.at = vec({ at[1] + delta[1], at[2] + delta[2], at[3] + delta[3] }, old_at or at)
    return new
end

--- at / rot may be nil (kept). old_at / old_rot (optional): the subtype reference, as for move.
function E.set_transform(kit, id, at, rot, old_at, old_rot)
    for name, v in pairs({ at = at, rot = rot }) do
        local ok, errors = check_vec(v, name)
        if not ok then return nil, errors end
    end
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    if at then p.at = vec(at, old_at or p.at) end
    if rot then p.rot = vec(rot, old_rot or p.rot) end
    return new
end

-- The rotation is about the KIT's axis (the part's parent frame), applied after its current rotation.
function E.rotate(kit, id, axis, degrees)
    if not AXES[axis] then return fail('axis', 'expected x, y or z') end
    if type(degrees) ~= 'number' or degrees ~= degrees or math.abs(degrees) == math.huge then return fail('degrees', 'expected a number') end
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    local r = { 0, 0, 0 }
    r[AXES[axis]] = degrees
    p.rot = vec(E.euler(KitMath.mul3(KitMath.basis(r), KitMath.basis(p.rot or { 0, 0, 0 }))), p.rot)
    return new
end

local function add_copy(new, src, mutate)
    local part = copy(src)
    part.id = E.unique_id(new, stem(src.id))
    if mutate then mutate(part) end
    new.parts[#new.parts + 1] = part
    return new, part.id
end

function E.duplicate(kit, id)
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    return add_copy(new, p)
end

-- A mirrored copy across the kit plane `axis = 0`: position negated on the axis, rotation conjugated by the mirror
-- (S·R·S), so the copy's placement is the mirror image of the original's.
-- shortcut: geometry not symmetric in the part's own frame on that axis is rotated, not reflected (kits have no
-- negative scale); upgrade with a `mirror` part field if an asymmetric piece needs a true reflection.
function E.mirror(kit, id, axis)
    local a = AXES[axis]
    if not a then return fail('axis', 'expected x, y or z') end
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    return add_copy(new, p, function(part)
        local at = copy(part.at or { 0, 0, 0 })
        at[a] = -at[a]
        part.at = vec(at)
        local b = KitMath.basis(part.rot or { 0, 0, 0 })
        for i = 1, 3 do for j = 1, 3 do if (i == a) ~= (j == a) then b[i][j] = -b[i][j] end end end
        part.rot = E.euler(b)
    end)
end

-- Removing a part also strips it from every variant's `remove` and its `set` keys (unless that variant `add`s a
-- part of the same id, which the keys then name). The last part cannot go: a kit needs one.
function E.remove(kit, id)
    local new, i = edit(kit, id)
    if not new then return nil, i end
    if #new.parts == 1 then return fail('parts', 'a kit needs at least one part') end
    table.remove(new.parts, i)
    for _, v in pairs(type(new.variants) == 'table' and new.variants or {}) do
        local readded = false
        for _, ap in ipairs(type(v.add) == 'table' and v.add or {}) do if ap.id == id then readded = true end end
        if type(v.remove) == 'table' then
            for k = #v.remove, 1, -1 do if v.remove[k] == id then table.remove(v.remove, k) end end
            if #v.remove == 0 then v.remove = nil end
        end
        if type(v.set) == 'table' and not readded then
            for key in pairs(copy(v.set)) do if tostring(key):match('^([^%.]+)%.') == id then v.set[key] = nil end end
            if next(v.set) == nil then v.set = nil end
        end
    end
    return new
end

--- material nil: inherit (allowed on a piece reference only).
function E.set_material(kit, id, material)
    local new, i, p = edit(kit, id)
    if not new then return nil, i end
    p.material = material
    return checked(new, i)
end

--- value nil: back to the param's default. Checked against the part's schema (positioned errors).
function E.set_param(kit, id, key, value)
    if type(key) ~= 'string' or key == '' then return fail('key', 'expected a param name') end
    local new, i, p = edit(kit, id)
    if not new then return nil, i end
    p.params = p.params or {}
    p.params[key] = copy(value)
    if next(p.params) == nil then p.params = nil end
    return checked(new, i)
end

-- A part's sockets in its own frame: a piece's for the part's params (KitPieces.sockets); other parts have none.
local function sockets_of(part)
    local P = rawget(_G, 'KitPieces')
    return part.piece and P and P.sockets(part.piece, part.params) or {}
end

--- A part's sockets in KIT space: { { id, facing (the piece's own), at = { x, y, z } } } ({} when it has none).
function E.part_sockets(part)
    local t = KitMath.compose(KitMath.identity(), part.at or { 0, 0, 0 }, part.rot or { 0, 0, 0 })
    local out = {}
    for i, s in ipairs(sockets_of(part)) do
        local w = KitMath.xform(t, v3(s.at))
        out[i] = { id = s.id, facing = s.facing, at = { w.x, w.y, w.z } }
    end
    return out
end
local function socket(part, sid, path)
    for _, s in ipairs(sockets_of(part)) do if s.id == sid then return s end end
    return nil, { { path = path, message = 'part ' .. tostring(part.id) .. ' has no socket ' .. tostring(sid) } }
end

-- The rotation taking unit a onto unit b (a 180° turn prefers the kit's Y axis, so an upturned part stays upright).
local function align(a, b)
    local c = KitMath.dot(a, b)
    if c > 1 - 1e-12 then return KitMath.basis({ 0, 0, 0 }) end
    if c < -1 + 1e-12 then
        local n = math.abs(a.y) < 0.9 and KitMath.norm(KitMath.sub(KitMath.v(0, 1, 0), KitMath.scale(a, a.y)))
            or KitMath.norm(KitMath.cross(a, KitMath.v(1, 0, 0)))
        local u = { n.x, n.y, n.z }
        local r = {}
        for i = 1, 3 do r[i] = {} for j = 1, 3 do r[i][j] = 2 * u[i] * u[j] - (i == j and 1 or 0) end end
        return r
    end
    local v, k = KitMath.cross(a, b), 1 / (1 + c)
    local X = { { 0, -v.z, v.y }, { v.z, 0, -v.x }, { -v.y, v.x, 0 } }
    local X2 = KitMath.mul3(X, X)
    local r = {}
    for i = 1, 3 do r[i] = {} for j = 1, 3 do r[i][j] = (i == j and 1 or 0) + X[i][j] + X2[i][j] * k end end
    return r
end

-- Place part `id` so its socket `sid` sits on target part `tid`'s socket `tsid`, facing it (directions opposite).
function E.snap_to_socket(kit, id, sid, tid, tsid)
    if id == tid then return fail('target', 'a part cannot snap to itself') end
    local ti, target = find(kit, tid)
    if not ti then return fail('target', 'no part ' .. tostring(tid)) end
    local ts, terr = socket(target, tsid, 'target_socket')
    if not ts then return nil, terr end
    local new, _, p = edit(kit, id)
    if not new then return nil, _ end
    local s, serr = socket(p, sid, 'socket')
    if not s then return nil, serr end
    local tt = KitMath.compose(KitMath.identity(), target.at or { 0, 0, 0 }, target.rot or { 0, 0, 0 })
    local tpoint, tdir = KitMath.xform(tt, v3(ts.at)), apply(tt.basis, v3(FACING[ts.facing]))
    local b = KitMath.basis(p.rot or { 0, 0, 0 })
    b = KitMath.mul3(align(apply(b, v3(FACING[s.facing])), KitMath.scale(tdir, -1)), b)
    p.rot = E.euler(b)
    local placed = apply(KitMath.basis(p.rot), v3(s.at))
    p.at = vec({ tpoint.x - placed.x, tpoint.y - placed.y, tpoint.z - placed.z })
    return new
end

return E
