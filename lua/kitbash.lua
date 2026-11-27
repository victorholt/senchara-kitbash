-- kitbash.lua -- KitBash: kit models from registered primitives and generators (docs/modding/kitbash.md).
-- Built-ins (kit_primitives.lua, kit_generators.lua) are only the first registrants: a mod registers its own the same
-- way, and a total conversion can unregister ours.
local K = { MAX_DEPTH = 4, TRIANGLE_BUDGET = 4000 }
local prims, gens = {}, {}

local function reg(store, what, id, def, fn)
    assert(type(id) == 'string' and id:match('^[%w_]+:[%w_]+$'), 'KitBash.' .. what .. ': id must look like mod:name')
    assert(type(def) == 'table' and type(def.params) == 'table' and type(def[fn]) == 'function',
        'KitBash.' .. what .. ': def needs a params schema and ' .. fn .. '()')
    store[id] = def
end
function K.register_primitive(id, def) reg(prims, 'register_primitive', id, def, 'build') end
function K.register_generator(id, def) reg(gens, 'register_generator', id, def, 'expand') end
function K.unregister(id) prims[id] = nil gens[id] = nil end
-- A part kind beyond primitive/generator, keyed by its part field (KitPieces registers `piece`):
-- def.check(part, path, errors) validates the reference; def.expand(part, path, errors) -> sub-parts, like a generator.
local kinds = {}
local PART_FIELDS = { id = true, primitive = true, generator = true, params = true, material = true, at = true, rot = true,
    node = true }
function K.register_part_kind(field, def)
    assert(type(field) == 'string' and not PART_FIELDS[field], 'KitBash.register_part_kind: field must be new')
    assert(type(def) == 'table' and type(def.check) == 'function' and type(def.expand) == 'function',
        'KitBash.register_part_kind: def needs check() and expand()')
    kinds[field] = def
end
function K.unregister_part_kind(field) kinds[field] = nil end
local sorted_keys = Std.sorted_keys

local function kind_of(part)
    for _, field in ipairs(sorted_keys(kinds)) do if part[field] ~= nil then return field, kinds[field] end end
end
function K.primitive(id) return prims[id] end
function K.generator(id) return gens[id] end
function K.ids(kind)
    local src, out = kind == 'generator' and gens or prims, {}
    for id in pairs(src) do out[#out + 1] = id end
    table.sort(out)
    return out
end

local function err(errors, path, msg) errors[#errors + 1] = { path = path, message = msg } end
local function safe_rel(p)
    return type(p) == 'string' and p ~= '' and p:sub(1, 1) ~= '/' and not p:find('\\', 1, true)
        and not p:find(':', 1, true) and not p:find('..', 1, true) and not p:find('//', 1, true)
end
K.safe_rel = safe_rel

-- `inherit`: the part may omit `material` (a piece's own parts take the reference's). A part-kind reference always may.
local function check_part(part, path, errors, ids, inherit)
    if type(part) ~= 'table' then return err(errors, path, 'expected an object') end
    if type(part.id) ~= 'string' or part.id == '' then err(errors, path .. '.id', 'required')
    elseif ids[part.id] then err(errors, path .. '.id', 'duplicate part id ' .. part.id)
    else ids[part.id] = true end
    local _, kdef = kind_of(part)
    local n = (part.primitive ~= nil and 1 or 0) + (part.generator ~= nil and 1 or 0)
    for f in pairs(kinds) do if part[f] ~= nil then n = n + 1 end end
    if n ~= 1 then
        return err(errors, path, 'needs exactly one of primitive, generator or ' .. table.concat(sorted_keys(kinds), ', '))
    end
    if kdef then kdef.check(part, path, errors) else
        local key = part.primitive ~= nil and 'primitive' or 'generator'
        local def = key == 'primitive' and prims[part.primitive] or gens[part.generator]
        if not def then err(errors, path .. '.' .. key, 'unknown ' .. key .. ' ' .. tostring(part[key]))
        else KitSchema.check(def.params, part.params, path .. '.params', errors) end
    end
    local M = rawget(_G, 'KitMaterials')
    if part.material == nil and (inherit or kdef) then -- taken from the enclosing part
    elseif type(part.material) ~= 'string' then err(errors, path .. '.material', 'required')
    elseif M and not M.get(part.material) then err(errors, path .. '.material', 'unknown kit material ' .. part.material) end
    for _, f in ipairs({ 'at', 'rot' }) do
        if part[f] ~= nil then KitSchema.check_value({ type = 'vec3' }, part[f], path .. '.' .. f, errors) end
    end
    if part.node ~= nil and not (type(part.node) == 'string' and part.node:match('^[%a_][%w_]*$')) then
        err(errors, path .. '.node', 'must be a node name (letters, digits, _)')
    end
    for _, k in ipairs(sorted_keys(part)) do
        if not PART_FIELDS[k] and not kinds[k] then err(errors, path .. '.' .. tostring(k), 'unknown field') end
    end
end
K.check_part = check_part

-- { { name = category, ids = { kit ids } } }, both sorted, 'Other' (a kit with no `category`) last. The dock's Kits tab
-- groups the same way (kit_dock.lua); kit.describe returns this list.
function K.categories()
    local C = rawget(_G, 'Content')
    local ok, set = pcall(function() return C.kits.all() end)
    local by = {}
    for id, def in pairs(ok and type(set) == 'table' and set or {}) do
        local name = type(def) == 'table' and type(def.category) == 'string' and def.category or 'Other'
        by[name] = by[name] or {}
        table.insert(by[name], id)
    end
    local names = sorted_keys(by)
    table.sort(names, function(a, b) if (a == 'Other') ~= (b == 'Other') then return b == 'Other' end return a < b end)
    local out = {}
    for _, name in ipairs(names) do table.sort(by[name]) out[#out + 1] = { name = name, ids = by[name] } end
    return out
end

-- `modular`: a kit that repeats along +X (fences, walls, bridges). See K.modular_run.
local MOD_FIELDS = { start = 'variant', middle = 'variant', ['end'] = 'variant', step = 'length', start_length = 'length', end_length = 'length' }
local function check_modular(kit, errors)
    local m = kit.modular
    if type(m) ~= 'table' then return err(errors, 'modular', 'expected an object') end
    for _, k in ipairs(sorted_keys(m)) do if not MOD_FIELDS[k] then err(errors, 'modular.' .. tostring(k), 'unknown field') end end
    for _, k in ipairs({ 'start', 'middle', 'end' }) do
        local v = m[k]
        if v == nil then
            if k == 'middle' then err(errors, 'modular.middle', 'required') end
        elseif type(v) ~= 'string' or type(kit.outputs) ~= 'table' or kit.outputs[v] == nil then
            err(errors, 'modular.' .. k, 'no output ' .. tostring(v))
        end
    end
    local function len(k, needed)
        local v = m[k]
        if v == nil then if needed then err(errors, 'modular.' .. k, 'required') end return end
        if not needed then return err(errors, 'modular.' .. k, 'only allowed with ' .. k:match('^(%a+)_')) end
        if type(v) ~= 'number' or v ~= v or v <= 0 or v == math.huge then err(errors, 'modular.' .. k, 'expected a length > 0') end
    end
    len('step', true)
    len('start_length', m.start ~= nil)
    len('end_length', m['end'] ~= nil)
end

-- A run with `n` middles (n >= 0): { { variant, offset } } in order along +X, and the run's total length. Each piece's
-- own x=0 sits at `offset`; a start occupies start_length, each middle step, an end end_length.
function K.modular_run(kit, n)
    local m = kit and kit.modular
    assert(type(m) == 'table', 'KitBash.modular_run: the kit has no modular block')
    assert(math.type(n) == 'integer' and n >= 0, 'KitBash.modular_run: n must be a whole number >= 0')
    local out, x = {}, 0
    if m.start then out[1] = { variant = m.start, offset = 0 } x = m.start_length end
    for _ = 1, n do out[#out + 1] = { variant = m.middle, offset = x } x = x + m.step end
    if m['end'] then out[#out + 1] = { variant = m['end'], offset = x } x = x + m.end_length end
    return out, x
end

-- opts.strict (default true): an unknown particle effect or condition is an error (editor, CLI). validate_set passes
-- { strict = false, warnings = {} } (boot / live reload): those go to opts.warnings and the kit is kept.
-- A kit template or instance (kit_templates.lua) is checked as the ordinary kit it resolves to; opts.template (set
-- by KitTemplates for a template) lets a kit with no outputs check every variant instead.
function K.validate(kit, opts)
    local errors = {}
    if type(kit) ~= 'table' then err(errors, '', 'expected an object') return errors end
    local T = rawget(_G, 'KitTemplates')
    if T and T.is_templated(kit) then return T.validate(kit, opts) end
    local all_variants = opts and opts.template and kit.outputs == nil
    for _, k in ipairs(sorted_keys(kit)) do
        if not ({ format = 1, version = 1, id = 1, category = 1, parts = 1, variants = 1, outputs = 1, modular = 1, sockets = 1, particles = 1, _source_mod = 1 })[k] then
            err(errors, tostring(k), 'unknown field')
        end
    end
    if kit.format ~= 'kit' then err(errors, 'format', 'must be "kit"') end
    if kit.version ~= 1 then err(errors, 'version', 'must be 1') end
    if type(kit.id) ~= 'string' or not kit.id:match('^[%w_]+:[%w_]+$') then err(errors, 'id', 'must look like mod:name') end
    if kit.category ~= nil and (type(kit.category) ~= 'string' or kit.category == '') then err(errors, 'category', 'expected a non-empty string') end
    local ids = {}
    if type(kit.parts) ~= 'table' or #kit.parts == 0 then err(errors, 'parts', 'needs at least one part')
    else for i, p in ipairs(kit.parts) do check_part(p, 'parts[' .. i .. ']', errors, ids) end end
    if kit.variants ~= nil and type(kit.variants) ~= 'table' then err(errors, 'variants', 'expected an object')
    elseif kit.variants then
        for _, name in ipairs(sorted_keys(kit.variants)) do
            local v, vp = kit.variants[name], 'variants.' .. name
            if type(v) ~= 'table' then err(errors, vp, 'expected an object') else
                for _, k in ipairs(sorted_keys(v)) do if k ~= 'add' and k ~= 'remove' and k ~= 'set' then err(errors, vp .. '.' .. tostring(k), 'unknown field') end end
                local vids = {}
                for id in pairs(ids) do vids[id] = true end
                local function tbl(f, what)
                    if v[f] ~= nil and type(v[f]) ~= 'table' then err(errors, vp .. '.' .. f, 'expected ' .. what) return {} end
                    return v[f] or {}
                end
                local vremove, vadd, vset = tbl('remove', 'a list'), tbl('add', 'a list'), tbl('set', 'an object')
                for i, r in ipairs(vremove) do
                    if not ids[r] then err(errors, vp .. '.remove[' .. i .. ']', 'no part ' .. tostring(r)) end
                    vids[r] = nil
                end
                for i, p in ipairs(vadd) do check_part(p, vp .. '.add[' .. i .. ']', errors, vids) end
                for _, key in ipairs(sorted_keys(vset)) do
                    local pid = tostring(key):match('^([^%.]+)%.')
                    if not pid or not vids[pid] then err(errors, vp .. '.set.' .. tostring(key), 'must start with an existing part id') end
                end
            end
        end
    end
    if all_variants then -- a template builds nothing itself
    elseif type(kit.outputs) ~= 'table' or next(kit.outputs) == nil then err(errors, 'outputs', 'needs at least one output')
    else
        for _, name in ipairs(sorted_keys(kit.outputs)) do
            local path = kit.outputs[name]
            if name ~= 'base' and not (type(kit.variants) == 'table' and kit.variants[name]) then err(errors, 'outputs.' .. name, 'no variant ' .. name)
            elseif not safe_rel(path) or not path:match('%.glb$') then err(errors, 'outputs.' .. name, 'must be a mod-relative .glb path') end
        end
    end
    if kit.modular ~= nil then check_modular(kit, errors) end
    local P = rawget(_G, 'KitPieces')
    if kit.sockets ~= nil and P then P.check_sockets(kit.sockets, 'sockets', errors) end
    local KPt = rawget(_G, 'KitParticles')
    if kit.particles ~= nil and KPt then KPt.check(kit, errors, opts) end
    local names = all_variants and sorted_keys(type(kit.variants) == 'table' and kit.variants or {}) or sorted_keys(kit.outputs or {})
    if all_variants then table.insert(names, 1, 'base') end
    if #errors == 0 then
        for _, name in ipairs(names) do
            if name ~= 'base' then -- values written by `set` are checked too
                local parts, bad = K.parts_for(kit, name)
                for _, key in ipairs(bad) do err(errors, 'variants.' .. name .. '.set.' .. key, 'goes through a value that is not an object') end
                local vids = {}
                for i, p in ipairs(parts) do check_part(p, 'variants.' .. name .. '.parts[' .. i .. ']', errors, vids) end
            end
        end
    end
    -- opts.mesh == false (validate_set, every game boot): the geometry pass -- every output's whole mesh, ~4.5 s of
    -- Lua for core's kits -- is left to the authoring paths (editor, bin/kit-build.sh) that write the GLBs the game draws.
    if #errors == 0 and not (opts and opts.mesh == false) then
        for _, name in ipairs(names) do
            local res, merrs = K.mesh(kit, name)
            for _, e in ipairs(merrs) do errors[#errors + 1] = e end
            if res and res.triangles > K.TRIANGLE_BUDGET then
                err(errors, 'outputs.' .. name, ('has %d triangles; the budget is %d'):format(res.triangles, K.TRIANGLE_BUDGET))
            end
        end
    end
    return errors
end

local function deep_copy(t)
    if type(t) ~= 'table' then return t end
    local r = {}
    for k, v in pairs(t) do r[k] = deep_copy(v) end
    return r
end

function K.parts_for(kit, variant)
    local T = rawget(_G, 'KitTemplates')
    if T and T.is_templated(kit) then kit = T.resolve(kit) or { parts = {} } end -- validate reports why
    local parts = deep_copy(kit.parts)
    if not variant or variant == 'base' then return parts end
    local v = (kit.variants or {})[variant] or {}
    local gone = {}
    for _, r in ipairs(v.remove or {}) do gone[r] = true end
    local out = {}
    for _, p in ipairs(parts) do if not gone[p.id] then out[#out + 1] = p end end
    for _, p in ipairs(v.add or {}) do out[#out + 1] = deep_copy(p) end
    local bad = {}
    for _, key in ipairs(sorted_keys(v.set or {})) do
        local segs = {}
        for s in tostring(key):gmatch('[^%.]+') do segs[#segs + 1] = #segs > 0 and tonumber(s) or s end -- part ids stay strings
        for _, p in ipairs(out) do
            if p.id == segs[1] then
                local t = p
                for i = 2, #segs - 1 do
                    if t[segs[i]] == nil then t[segs[i]] = {} end
                    t = t[segs[i]]
                    if type(t) ~= 'table' then break end
                end
                if type(t) == 'table' and #segs > 1 then t[segs[#segs]] = deep_copy(v.set[key]) else bad[#bad + 1] = key end
            end
        end
    end
    return out, bad
end

-- ⚑ NODES: a part with `node = "<name>"` (and everything it expands to) is emitted as its own named mesh node, pivoted at
-- that part's origin -- a door's leaf swings about its hinge (doors.md). `node` = { name, pivot } inherited downward.
local function expand_part(part, parent, depth, out, errors, path, material, node)
    if type(part) ~= 'table' then return err(errors, path, 'expected an object') end
    local t = KitMath.compose(parent, part.at or { 0, 0, 0 }, part.rot or { 0, 0, 0 })
    material = part.material or material
    if type(part.node) == 'string' then node = { name = part.node, pivot = t.origin } end
    if part.primitive then
        local def = prims[part.primitive]
        if not def then return err(errors, path .. '.primitive', 'unknown primitive ' .. tostring(part.primitive)) end
        local params = KitSchema.check(def.params, part.params, path .. '.params', errors)
        if material == nil then return err(errors, path .. '.material', 'required (nothing to inherit it from)') end
        local M = rawget(_G, 'KitMaterials') -- a piece param can carry a material id no check_part saw
        if M and not M.get(material) then return err(errors, path .. '.material', 'unknown kit material ' .. tostring(material)) end
        out[#out + 1] = { primitive = part.primitive, params = params, transform = t, material = material, part = path,
                           node = node }
        return
    end
    if depth >= K.MAX_DEPTH then return err(errors, path, 'generators and pieces nest deeper than ' .. K.MAX_DEPTH) end
    local field, kdef = kind_of(part)
    local key = field or 'generator'
    local name, before, ok, sub = tostring(part[key]), #errors, nil, nil
    if kdef then -- a registered part kind expands like a generator (pieces: kit_pieces.lua)
        ok, sub = pcall(kdef.expand, part, path, errors)
        if ok and #errors > before then return end
    else
        local def = gens[part.generator]
        if not def then return err(errors, path .. '.generator', 'unknown generator ' .. name) end
        local params = KitSchema.check(def.params, part.params, path .. '.params', errors)
        if #errors > before then return end
        ok, sub = pcall(def.expand, params)
    end
    if not ok then return err(errors, path .. '.' .. key, key .. ' ' .. name .. ' failed: ' .. tostring(sub)) end
    if type(sub) ~= 'table' then return err(errors, path .. '.' .. key, key .. ' ' .. name .. ' returned ' .. type(sub) .. ', not a list of parts') end
    for i, sp in ipairs(sub) do expand_part(sp, t, depth + 1, out, errors, path .. '>' .. i, material, node) end
end

-- kit -> primitive instances in kit space, plus positioned errors.
function K.expand(kit, variant)
    local out, errors = {}, {}
    for i, p in ipairs(K.parts_for(kit, variant)) do expand_part(p, KitMath.identity(), 0, out, errors, 'parts[' .. i .. ']', nil) end
    return out, errors
end

local function density(id)
    local M = rawget(_G, 'KitMaterials')
    local m = M and M.get(id)
    return m and m.texel_density or 256
end

-- -> KitMesh.build's result plus `part_bounds` (see K.part_bounds), {} | nil, errors
function K.mesh(kit, variant)
    local list, errors = K.expand(kit, variant)
    if #errors > 0 then return nil, errors end
    local res = KitMesh.build(list, { density = density })
    local parts, by = K.parts_for(kit, variant), {}
    for idx, b in pairs(res.bounds) do -- an instance's `part` path starts with its top-level part: parts[i]
        local p = parts[tonumber(list[idx].part:match('^parts%[(%d+)%]'))]
        local id = p and tostring(p.id)
        local have = id and by[id]
        if id and not have then by[id] = { min = { x = b.min.x, y = b.min.y, z = b.min.z }, max = { x = b.max.x, y = b.max.y, z = b.max.z } }
        elseif have then
            for _, a in ipairs({ 'x', 'y', 'z' }) do
                have.min[a], have.max[a] = math.min(have.min[a], b.min[a]), math.max(have.max[a], b.max[a])
            end
        end
    end
    res.part_bounds = by
    return res, {}
end

-- { [top-level part id] = { min = { x, y, z }, max = { x, y, z } } } in kit space for `variant` (default base): every
-- emitted face of the part's expansion, hidden ones included. -> bounds | nil, errors
function K.part_bounds(kit, variant)
    local res, errors = K.mesh(kit, variant)
    return res and res.part_bounds, errors
end

-- The build tool's Lua half (game/tools/kit_build.gd). Never throws: errors come back positioned.
-- -> { ok, errors, id, mod, outputs = { { variant, path, surfaces, triangles } }, materials = { id = catalog row } }
function K.cli_mesh(text, mod)
    local def, why = ContentJson.decode(text)
    if type(def) ~= 'table' then return { ok = false, errors = { { path = '', message = 'not JSON: ' .. tostring(why) } } } end
    local vok, errors = pcall(K.validate, def)
    if not vok then errors = { { path = '', message = tostring(errors) } } end
    if #errors > 0 then return { ok = false, errors = errors } end
    local outputs, used = {}, {}
    for _, name in ipairs(sorted_keys(def.outputs or {})) do -- a template has none: it validates, builds nothing
        local res, merrs = K.mesh(def, name)
        if not res then return { ok = false, errors = merrs } end
        for _, s in ipairs(res.surfaces) do if s.material then used[s.material] = true end end
        outputs[#outputs + 1] = { variant = name, path = def.outputs[name], surfaces = res.surfaces, triangles = res.triangles,
            nodes = res.nodes }
    end
    local materials, M = {}, rawget(_G, 'KitMaterials')
    for _, row in ipairs(M and M.catalog() or {}) do if used[row.id] then materials[row.id] = row end end
    -- a template's build rebuilds every enabled mod's instance of it, each into its own mod (KitBuildService)
    local T = rawget(_G, 'KitTemplates')
    local instances = T and def.template == nil and def.params ~= nil and T.build_instances(def, T.instance_files(def.id), K.cli_mesh) or nil
    return { ok = true, errors = {}, id = def.id, category = def.category, mod = mod, outputs = outputs, materials = materials,
        instances = instances }
end

-- Content.resolve hook: log and drop an invalid kit (pattern: MapLayout.validate_set). Templates answer from `set`;
-- instances go after every other kit, so an instance of a dropped template is dropped too. Structural checks only: the
-- geometry checks (a failing generator, the triangle budget) run in K.validate without opts.mesh = false -- the editor,
-- bin/kit-build.sh -- not at every game start (docs/performance/2026-11-08-load-time).
function K.validate_set(set)
    local T = rawget(_G, 'KitTemplates')
    local ids, later = {}, {}
    for _, id in ipairs(sorted_keys(set)) do
        local list = type(set[id]) == 'table' and set[id].template ~= nil and later or ids
        list[#list + 1] = id
    end
    for _, id in ipairs(later) do ids[#ids + 1] = id end
    for _, id in ipairs(ids) do
        local warnings = {}
        local opts = { strict = false, warnings = warnings, mesh = false }
        local ok, errors
        if T then ok, errors = pcall(T.with_kits, set, K.validate, set[id], opts) else ok, errors = pcall(K.validate, set[id], opts) end
        if not ok then errors = { { path = '', message = tostring(errors) } } end
        if #errors > 0 then
            log("[Content] dropped kit '" .. tostring(id) .. "': " .. errors[1].path .. ': ' .. errors[1].message)
            set[id] = nil
        else
            for _, w in ipairs(warnings) do
                -- an unknown effect: Particles.row_entries skips the entry; an unknown condition never holds, so
                -- the entry stays off until a mod registers it (Particles.active looks it up each evaluation)
                local what = w.path:find('.when', 1, true) and 'entry off until the condition is registered' or 'entry skipped'
                log("[Content] WARN kits '" .. tostring(id) .. "': " .. w.path .. ': ' .. w.message .. ' -- ' .. what .. ', kit kept')
            end
        end
    end
    return set
end

return K
