-- kit_templates.lua -- KitTemplates: kit templates and kit instances (docs/modding/kitbash.md "Kit templates").
-- A TEMPLATE is a kit with a `params` schema (every param has a default) whose values may be '$name' (or arithmetic
-- over params) anywhere a piece's part may: parts, variant add/set, at/rot, materials. It may carry `connections`,
-- the 16-entry port-mask table { "<mask>": { variant, rotation } } a structure def reads through an instance.
-- An INSTANCE is { format, version, id, template, params, outputs }: no parts or variants of its own. Both resolve to
-- an ordinary kit (KitBash.parts_for / validate / mesh do it), substituted with KitPieces.subst -- one implementation.
local T = {}
local pending -- the kit set being validated (Content resolve, tests): get() answers from it alone

local function err(errors, path, msg) errors[#errors + 1] = { path = path, message = msg } end
local sorted_keys = Std.sorted_keys

-- ⚠ Resolve-safe like KitPieces.get: during the kits resolve the set being validated answers.
function T.get(id)
    if pending then return pending[id] end
    local C = rawget(_G, 'Content')
    local kind = C and C.kits
    if not kind then return nil end
    local set = kind._resolved_set and kind._resolved_set() or nil
    if set then return set[id] end
    local ok, def = pcall(kind.get, id)
    return ok and def or nil
end

-- Run fn() with `set` ({ id = kit }) as the only kits get() sees.
function T.with_kits(set, fn, ...)
    local before = pending
    pending = set
    local res = table.pack(pcall(fn, ...))
    pending = before
    if not res[1] then error(res[2], 0) end
    return table.unpack(res, 2, res.n)
end

function T.is_templated(kit) return type(kit) == 'table' and (kit.template ~= nil or kit.params ~= nil) end

local SKIP = { params = true, connections = true, template = true, _source_mod = true }
local function substituted(tpl, pm, errors)
    local out = {}
    for _, k in ipairs(sorted_keys(tpl)) do
        if not SKIP[k] then out[k] = KitPieces.subst(tpl[k], pm, tostring(k), errors) end
    end
    return out
end

-- A template part (in `parts` or a variant's `add`) may carry `if = "$<bool param>"`: after substitution a part whose
-- `if` is false is dropped and the key is stripped, so a param left at its default changes nothing a build writes.
local function drop_unmet(out, errors)
    local function filter(list, path)
        if type(list) ~= 'table' then return list end
        local kept = {}
        for i, p in ipairs(list) do
            local cond = type(p) == 'table' and p['if']
            if cond == nil then kept[#kept + 1] = p
            elseif type(cond) ~= 'boolean' then err(errors, path .. '[' .. i .. '].if', 'expected a bool param')
            else
                p['if'] = nil
                if cond then kept[#kept + 1] = p end
            end
        end
        return kept
    end
    out.parts = filter(out.parts, 'parts')
    for _, name in ipairs(sorted_keys(type(out.variants) == 'table' and out.variants or {})) do
        local v = out.variants[name]
        if type(v) == 'table' and v.add ~= nil then v.add = filter(v.add, 'variants.' .. name .. '.add') end
    end
    return out
end

-- By design an instance draws parts only: sockets, modular runs and particles stay on plain kits, because their
-- readers (KitParticles, KitBash.modular_run, the editor) take the kit as written, not resolved.
local PLAIN_ONLY = { 'modular', 'particles', 'sockets' }

-- A template's own check: its params schema, no plain-kit-only field, and that no '$' names what a part IS.
local function template_problems(tpl, errors)
    for _, f in ipairs(PLAIN_ONLY) do
        if tpl[f] ~= nil then err(errors, f, 'a template cannot declare ' .. f .. ' (instances draw parts only)') end
    end
    if not KitPieces.check_params(tpl.params, 'params', errors) then return end
    local function ids(list, path)
        for i, p in ipairs(type(list) == 'table' and list or {}) do
            for _, f in ipairs({ 'id', 'primitive', 'piece', 'generator' }) do
                local v = type(p) == 'table' and p[f]
                if type(v) == 'string' and v:sub(1, 1) == '$' then err(errors, path .. '[' .. i .. '].' .. f, 'cannot be a $param') end
            end
        end
    end
    ids(tpl.parts, 'parts')
    for _, name in ipairs(sorted_keys(type(tpl.variants) == 'table' and tpl.variants or {})) do
        local v = tpl.variants[name]
        if type(v) == 'table' then ids(v.add, 'variants.' .. name .. '.add') end
    end
end

--- kit -> the ordinary kit it stands for (a plain kit is returned as is), or nil after appending positioned errors.
--- An instance takes its id, format, version and outputs from itself, everything else from the template.
function T.resolve(kit, errors)
    errors = errors or {}
    if not T.is_templated(kit) then return kit end
    local before = #errors
    if kit.template == nil then
        template_problems(kit, errors)
        if #errors > before then return nil end
        local out = drop_unmet(substituted(kit, KitSchema.check(kit.params, nil, 'params', errors), errors), errors)
        return #errors == before and out or nil
    end
    local id = kit.template
    local tpl = type(id) == 'string' and T.get(id) or nil
    if type(tpl) ~= 'table' then err(errors, 'template', 'no kit ' .. tostring(id)) return nil end
    if tpl.template ~= nil then err(errors, 'template', id .. ' is itself an instance') return nil end
    if type(tpl.params) ~= 'table' then err(errors, 'template', id .. ' is not a template (it has no params)') return nil end
    for _, f in ipairs(PLAIN_ONLY) do
        if tpl[f] ~= nil then err(errors, 'template', id .. ' declares ' .. f .. ', which an instance cannot carry') return nil end
    end
    local pm = KitSchema.check(tpl.params, kit.params, 'params', errors)
    if #errors > before then return nil end
    local out = drop_unmet(substituted(tpl, pm, errors), errors)
    if #errors > before then return nil end
    out.id, out.format, out.version, out.outputs = kit.id, kit.format, kit.version, kit.outputs
    return out
end

-- The template's `connections`: all 16 masks, each { variant = <one of its variants>, rotation = 0..3 }.
local function check_connections(tpl, errors)
    local c = tpl.connections
    if type(c) ~= 'table' then return err(errors, 'connections', 'expected an object') end
    for _, k in ipairs(sorted_keys(c)) do
        local n = tonumber(k)
        if not (type(k) == 'string' and k:match('^%d+$') and n <= 15) then err(errors, 'connections.' .. tostring(k), 'not a port mask 0..15') end
    end
    for mask = 0, 15 do
        local e, path = c[tostring(mask)], 'connections.' .. mask
        if type(e) ~= 'table' then err(errors, path, 'required (every mask 0..15)')
        else
            if type(e.variant) ~= 'string' or type(tpl.variants) ~= 'table' or tpl.variants[e.variant] == nil then
                err(errors, path .. '.variant', 'no variant ' .. tostring(e.variant))
            end
            local r = e.rotation
            if not (type(r) == 'number' and r % 1 == 0 and r >= 0 and r <= 3) then
                err(errors, path .. '.rotation', 'expected a quarter turn 0..3')
            end
            -- `offsets` (2026-11-04, walls on the room edge; replaced 2026-10-23's `edge` / `inner` and the jog T):
            -- { "<x><z>": variant } the model drawn with its post moved off the cell centre, in this piece's own frame,
            -- each of x, z one of n (toward -x / -z), z (centred), p (toward +x / +z) (structure_wall_edge.lua)
            if e.offsets ~= nil and type(e.offsets) ~= 'table' then err(errors, path .. '.offsets', 'expected an object') end
            for _, k in ipairs(sorted_keys(type(e.offsets) == 'table' and e.offsets or {})) do
                if not (type(k) == 'string' and k:match('^[nzp][nzp]$')) then err(errors, path .. '.offsets.' .. tostring(k), 'not a post offset (two of n z p)')
                elseif type(tpl.variants) ~= 'table' or tpl.variants[e.offsets[k]] == nil then err(errors, path .. '.offsets.' .. k, 'no variant ' .. tostring(e.offsets[k])) end
            end
            -- `sides` (2026-11-03, bridges side by side): { "<open sides 1..15, this piece's own frame>": variant } drawn
            -- when same-family pieces running the same way stand beside it (StructureConnections side_mask)
            if e.sides ~= nil and type(e.sides) ~= 'table' then err(errors, path .. '.sides', 'expected an object') end
            for _, k in ipairs(sorted_keys(type(e.sides) == 'table' and e.sides or {})) do
                local n = tonumber(k)
                if not (type(k) == 'string' and k:match('^%d+$') and n >= 1 and n <= 15) then err(errors, path .. '.sides.' .. tostring(k), 'not a side mask 1..15')
                elseif type(tpl.variants) ~= 'table' or tpl.variants[e.sides[k]] == nil then err(errors, path .. '.sides.' .. k, 'no variant ' .. tostring(e.sides[k])) end
            end
            for _, f in ipairs(sorted_keys(e)) do
                if f ~= 'variant' and f ~= 'rotation' and f ~= 'offsets' and f ~= 'sides' then err(errors, path .. '.' .. tostring(f), 'unknown field') end
            end
        end
    end
end

local INSTANCE_FIELDS = { format = 1, version = 1, id = 1, category = 1, template = 1, params = 1, outputs = 1, _source_mod = 1 }

--- KitBash.validate for a template or an instance. Errors inside the expanded template name it.
function T.validate(kit, opts)
    local errors = {}
    if kit.template ~= nil then
        for _, k in ipairs(sorted_keys(kit)) do if not INSTANCE_FIELDS[k] then err(errors, tostring(k), 'unknown field') end end
        if kit.params ~= nil and type(kit.params) ~= 'table' then err(errors, 'params', 'expected an object') end
        if type(kit.outputs) == 'table' then
            local tpl = type(kit.template) == 'string' and T.get(kit.template)
            if type(tpl) ~= 'table' or tpl.template ~= nil or tpl.params == nil then tpl = nil end -- resolve says why
            for _, name in ipairs(sorted_keys(kit.outputs)) do
                if name ~= 'base' and type(tpl) == 'table' and not (type(tpl.variants) == 'table' and tpl.variants[name]) then
                    err(errors, 'outputs.' .. name, 'no variant ' .. name .. ' in template ' .. kit.template)
                end
            end
        end
        if #errors > 0 then return errors end
    elseif kit.connections ~= nil then
        check_connections(kit, errors)
    end
    local res = T.resolve(kit, errors)
    if not res then return errors end
    local sub = {}
    for k, v in pairs(opts or {}) do sub[k] = v end
    sub.template = kit.template == nil
    for _, e in ipairs(KitBash.validate(res, sub)) do
        if kit.template ~= nil and not e.path:match('^outputs') and e.path ~= 'id' and e.path ~= 'format' and e.path ~= 'version' then
            e.message = e.message .. ' (in template ' .. kit.template .. ')'
        end
        errors[#errors + 1] = e
    end
    return errors
end

--- A structure's `connections.kit`: the kit instance's 16 masks as StructureConnections reads them,
--- { [mask] = { visual = 'mod://<mod>/<output>', rotation } }, or nil and why.
function T.connection_variants(kit_id)
    local kit = T.get(kit_id)
    if type(kit) ~= 'table' then return nil, 'no kit ' .. tostring(kit_id) end
    local tpl = kit.template ~= nil and T.get(kit.template) or kit
    local c = type(tpl) == 'table' and tpl.connections
    if type(c) ~= 'table' then return nil, 'kit ' .. kit_id .. ' has no connections table' end
    local mod, out = kit._source_mod, {}
    if type(mod) ~= 'string' then return nil, 'kit ' .. kit_id .. ' has no source mod' end
    for mask = 0, 15 do
        local e = c[tostring(mask)] or {}
        local path = type(kit.outputs) == 'table' and kit.outputs[e.variant] or nil
        local visual = type(path) == 'string' and ('mod://' .. mod .. '/' .. path) or nil
        -- ⚑ A variant whose `if` parts all dropped (a painted road's inner cell: no slab, no edge) has nothing to
        -- build: it needs no output and its mask draws nothing (visual ''). Any other missing output is an error.
        if not visual and #(KitBash.parts_for(kit, e.variant)) == 0 then visual = '' end
        if not visual then return nil, 'kit ' .. kit_id .. ' has no output for variant ' .. tostring(e.variant) .. ' (mask ' .. mask .. ')' end
        out[mask] = { visual = visual, rotation = math.tointeger(e.rotation) or e.rotation }
        -- an offset model the instance did not build is simply absent: the snapshot then keeps the def's walls centred
        for code, name in pairs(type(e.offsets) == 'table' and e.offsets or {}) do
            local p = type(kit.outputs) == 'table' and kit.outputs[name] or nil
            if type(p) == 'string' then
                out[mask].offset_visuals = out[mask].offset_visuals or {}
                out[mask].offset_visuals[code] = 'mod://' .. mod .. '/' .. p
            end
        end
        -- likewise a side variant the instance did not build: that side stays railed
        for k, name in pairs(type(e.sides) == 'table' and e.sides or {}) do
            local p = type(kit.outputs) == 'table' and kit.outputs[name] or nil
            if type(p) == 'string' then
                out[mask].side_visuals = out[mask].side_visuals or {}
                out[mask].side_visuals[tonumber(k)] = 'mod://' .. mod .. '/' .. p
            end
        end
    end
    return out
end

--- How far a wall kit's pieces move to put the wall's face on its cell edge (0.5 - thickness / 2), or nil when some
--- corner (masks 3 6 9 12), T (7 11 13 14) or the cross (15) lacks one of its eight off-centre `offsets` models.
local OFF_CENTRE = { 'nn', 'nz', 'np', 'zn', 'zp', 'pn', 'pz', 'pp' }
function T.edge_offset(kit_id, variants)
    if type(variants) ~= 'table' then return nil end
    for _, m in ipairs({ 3, 6, 9, 12, 7, 11, 13, 14, 15 }) do
        local o = variants[m].offset_visuals
        if type(o) ~= 'table' then return nil end
        for _, code in ipairs(OFF_CENTRE) do if not o[code] then return nil end end
    end
    local kit = T.get(kit_id)
    local tpl = kit.template ~= nil and T.get(kit.template) or kit
    local th = type(kit.params) == 'table' and kit.params.thickness
    if type(th) ~= 'number' then th = type(tpl.params) == 'table' and type(tpl.params.thickness) == 'table' and tpl.params.thickness.default end
    return type(th) == 'number' and 0.5 - th / 2 or nil
end

--- How deep a wall kit's piece reaches across its cell: its `thickness`, or its `post_width` where a post stands in the
--- piece (every piece but a straight run, and a straight run too with `mid_post`). nil when the kit has no thickness.
--- (Measured 2026-11-01: plaster_wall_straight.glb is 0.28 deep -- its mid post -- not its 0.22 frame.)
function T.wall_depth(kit_id, straight)
    local kit = T.get(kit_id)
    if type(kit) ~= 'table' then return nil end
    local tpl = kit.template ~= nil and T.get(kit.template) or kit
    local function param(name)
        local v = type(kit.params) == 'table' and kit.params[name] or nil
        if v == nil and type(tpl) == 'table' and type(tpl.params) == 'table' and type(tpl.params[name]) == 'table' then v = tpl.params[name].default end
        return v
    end
    local th, pw = param('thickness'), param('post_width')
    if type(th) ~= 'number' then return nil end
    if type(pw) == 'number' and (not straight or param('mid_post') == true) then return math.max(th, pw) end
    return th
end

--- Fill `connections.variants` of every def in `defs` that names `connections.kit` (in place, so references a
--- system took stay valid). A kit that cannot answer logs and leaves the def on its base visual.
function T.fill_structures(defs)
    for _, id in ipairs(sorted_keys(type(defs) == 'table' and defs or {})) do
        local c = type(defs[id]) == 'table' and defs[id].connections
        if type(c) == 'table' and type(c.kit) == 'string' then
            local variants, why = T.connection_variants(c.kit)
            c.variants = variants -- nil when the kit cannot answer: a stale table must not outlive its kit
            if not variants then log("[Content] WARN structures '" .. tostring(id) .. "': connections.kit: " .. why .. ' -- base visual only') end
        end
        -- `depth_kits` tiers (StructureConnections): each tier's kit fills its own variants the same way
        for i, t in ipairs(type(c) == 'table' and type(c.depth_kits) == 'table' and c.depth_kits or {}) do
            if type(t) == 'table' and type(t.kit) == 'string' then
                local variants, why = T.connection_variants(t.kit)
                t.variants = variants
                if not variants then log("[Content] WARN structures '" .. tostring(id) .. "': connections.depth_kits[" .. i .. '].kit: ' .. why) end
            end
        end
    end
end

--- Every enabled mod's kit file that is an instance of template `id`: { { mod, path, text } }, mods in load order,
--- files by name. Files, not Content: an instance that fails validation was dropped at boot, and must still report.
function T.instance_files(id)
    local out = {}
    for _, m in ipairs(mods.list()) do
        local names = modfiles.list(m.id, 'data/kits', '.json') or {}
        table.sort(names)
        for _, name in ipairs(names) do
            local path = 'data/kits/' .. name
            local text = modfiles.read(m.id, path)
            local ok, def = pcall(ContentJson.decode, text or '')
            if ok and type(def) == 'table' and def.template == id then out[#out + 1] = { mod = m.id, path = path, text = text } end
        end
    end
    return out
end

--- A template build's instances: each file through `mesh` (KitBash.cli_mesh) with `tpl` (the template IN HAND: the
--- file being built, which Content may not have reloaded yet) as the only template. -> { cli_mesh result + file, mod }
--- in `files` order; one that raises or fails reports its own errors and the rest still build.
function T.build_instances(tpl, files, mesh)
    local out = {}
    for i, f in ipairs(files) do
        local ok, r = pcall(T.with_kits, { [tpl.id] = tpl }, mesh, f.text, f.mod)
        if not ok or type(r) ~= 'table' then r = { ok = false, errors = { { path = '', message = tostring(r) } } } end
        r.file, r.mod = f.mod .. '/' .. f.path, f.mod
        out[i] = r
    end
    return out
end

--- Fill the game's structures once content resolves, and again on any structure or kit reload.
function T.install()
    if T._refs then hooks.off('content_resolved', T._refs[1]) hooks.off('content_reloaded', T._refs[2]) end
    T._refs = {
        hooks.on('content_resolved', function(reg)
            if reg == rawget(_G, 'Content') then T.fill_structures(rawget(_G, 'STRUCTURE_TYPES')) end
        end),
        hooks.on('content_reloaded', function(kind)
            if kind == 'structures' or kind == 'kits' then T.fill_structures(rawget(_G, 'STRUCTURE_TYPES')) end
        end),
    }
end

return T
