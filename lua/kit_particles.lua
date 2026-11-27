-- kit_particles.lua -- KitParticles: a kit's `particles` list (docs/modding/kitbash.md "Particles"; spec
-- 2026-10-22-kit-particles-design.md §2-§3). Validation (called from KitBash.validate) and the socket -> kit-space
-- resolve, per output. Particles are metadata: they never change a built GLB.
--
-- An entry: { id, name?, socket?, at?, when?, enabled? }. `socket` is "<part id>.<socket id>" (a piece part's socket,
-- with that part's params, at and rot: KitEdit.part_sockets) or "<socket id>" (the kit's own `sockets`); `at` is an
-- offset from it in KIT axes (a socket marks a point; its facing never turns the offset), or a kit-space point when
-- there is no socket. Kit space is the structure-local frame a def's `particles[i].at` uses: nothing adds a cell centre.
local KP = {}
local FIELDS = { id = 1, name = 1, socket = 1, at = 1, when = 1, enabled = 1 }

local function err(errors, path, msg, extra)
    local e = { path = path, message = msg }
    if extra then for k, v in pairs(extra) do e[k] = v end end
    errors[#errors + 1] = e
end
local function num(v) return type(v) == 'number' and v == v and v ~= math.huge and v ~= -math.huge end
local sorted_keys = Std.sorted_keys
local function is_list(t) return type(t) == 'table' and (next(t) == nil or t[1] ~= nil) end

--- The name an entry is known by (a structure def and the KitEdit ops refer to it): `name`, else `id`.
function KP.name_of(entry)
    if type(entry) ~= 'table' then return nil end
    if type(entry.name) == 'string' and entry.name ~= '' then return entry.name end
    return type(entry.id) == 'string' and entry.id or nil
end

-- One output's socket points in kit space ({ ["part.socket"] = {x,y,z}, ["kit socket"] = {x,y,z} }) and part ids.
local function points(kit, variant)
    local pts, parts = {}, {}
    for _, p in ipairs(KitBash.parts_for(kit, variant)) do
        if type(p) == 'table' and type(p.id) == 'string' then
            parts[p.id] = true
            for _, s in ipairs(KitEdit.part_sockets(p)) do pts[p.id .. '.' .. tostring(s.id)] = s.at end
        end
    end
    for _, s in ipairs(type(kit.sockets) == 'table' and kit.sockets or {}) do
        local a = type(s) == 'table' and s.at
        if type(s) == 'table' and type(s.id) == 'string' and type(a) == 'table' and num(a[1]) and num(a[2]) and num(a[3]) then
            pts[s.id] = { a[1], a[2], a[3] }
        end
    end
    return pts, parts
end

local function outputs(kit)
    return type(kit.outputs) == 'table' and sorted_keys(kit.outputs) or { 'base' }
end

-- The union of every output's socket points and part ids, or nil when the parts cannot be expanded (their own
-- errors are reported by KitBash.validate).
local function all_points(kit)
    local ok, pts, parts = pcall(function()
        local P, Q = {}, {}
        for _, name in ipairs(outputs(kit)) do
            local p, q = points(kit, name)
            for k, v in pairs(p) do P[k] = v end
            for k in pairs(q) do Q[k] = true end
        end
        return P, Q
    end)
    if ok then return pts, parts end
    return nil
end

--- Check `kit.particles` into `errors` ({ path, message }). opts.strict (default true): an unknown effect or
--- condition is an error. Not strict (boot / live reload): such entries go to opts.warnings instead (the kit is kept,
--- the entry stays off: Particles.row_entries skips an unknown effect, an unknown condition never holds).
function KP.check(kit, errors, opts)
    opts = opts or {}
    local strict = opts.strict ~= false
    local list = type(kit) == 'table' and kit.particles or nil
    if list == nil then return errors end
    if not is_list(list) then err(errors, 'particles', 'expected a list') return errors end
    local Pt, V = rawget(_G, 'Particles'), rawget(_G, 'ParticleValidate')
    local found = {}
    local function missing(e)
        if strict then errors[#errors + 1] = e elseif opts.warnings then opts.warnings[#opts.warnings + 1] = e end
    end
    local pts, parts = nil, nil
    local names = {}
    for i, a in ipairs(list) do
        local p = 'particles[' .. i .. ']'
        if type(a) ~= 'table' then err(errors, p, 'expected an object') else
            for _, k in ipairs(sorted_keys(a)) do if not FIELDS[k] then err(errors, p .. '.' .. tostring(k), 'unknown field') end end
            if type(a.id) ~= 'string' or a.id == '' then err(errors, p .. '.id', 'required')
            elseif not a.id:match('^[%w_]+:[%w_]+$') then err(errors, p .. '.id', 'must look like mod:name')
            elseif not (Pt and Pt.def(a.id)) then
                missing({ path = p .. '.id', message = 'unknown particle effect ' .. a.id, missing = true })
            end
            if a.name ~= nil and (type(a.name) ~= 'string' or a.name == '') then
                err(errors, p .. '.name', 'expected a non-empty string')
            end
            local nm = KP.name_of(a)
            if nm then
                if names[nm] then err(errors, p .. '.name', 'duplicate name ' .. nm) end
                names[nm] = true
            end
            if a.socket ~= nil then
                if type(a.socket) ~= 'string' or a.socket == '' then err(errors, p .. '.socket', 'expected a socket name')
                else
                    if pts == nil and not found.points then pts, parts = all_points(kit) found.points = true end
                    if pts and not pts[a.socket] then
                        local pid = a.socket:match('^([^%.]+)%.')
                        if pid and not parts[pid] then err(errors, p .. '.socket', 'no part ' .. pid)
                        else err(errors, p .. '.socket', 'no socket ' .. a.socket .. ' in any output') end
                    end
                end
            end
            if a.at ~= nil and (type(a.at) ~= 'table' or #a.at ~= 3 or not (num(a.at[1]) and num(a.at[2]) and num(a.at[3]))) then
                err(errors, p .. '.at', 'expected 3 numbers')
            end
            if a.when ~= nil and V then
                local werr = V.when(a.when, p .. '.when', {})
                for _, e in ipairs(werr) do if e.missing then missing(e) else errors[#errors + 1] = e end end
            end
            if a.enabled ~= nil and type(a.enabled) ~= 'boolean' then err(errors, p .. '.enabled', 'expected a boolean') end
        end
    end
    return errors
end

local function clean(v)
    local E = rawget(_G, 'KitEdit')
    return E and E.clean(v) or v
end

--- The entries of output `variant` (default base) in KIT space: { { name, id, at = {x,y,z}, when } }, in file order.
--- Disabled entries and entries whose socket this output lacks are omitted. Never throws ({} for a malformed kit).
function KP.resolve(kit, variant)
    local list = type(kit) == 'table' and kit.particles or nil
    if not is_list(list) or list[1] == nil then return {} end
    local ok, out = pcall(function()
        local pts = points(kit, variant)
        local res = {}
        for _, a in ipairs(list) do
            if type(a) == 'table' and a.enabled ~= false and type(a.id) == 'string' then
                local base = { 0, 0, 0 }
                local skip = false
                if type(a.socket) == 'string' then
                    base = pts[a.socket]
                    skip = base == nil
                end
                if not skip then
                    local off = type(a.at) == 'table' and a.at or { 0, 0, 0 }
                    res[#res + 1] = { name = KP.name_of(a), id = a.id, when = a.when,
                        at = { clean(base[1] + (off[1] or 0)), clean(base[2] + (off[2] or 0)), clean(base[3] + (off[3] or 0)) } }
                end
            end
        end
        return res
    end)
    return ok and out or {}
end

return KP
