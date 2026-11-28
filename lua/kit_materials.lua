-- kit_materials.lua -- KitMaterials: procedural kit materials (docs/modding/kitbash.md "Kit materials").
-- Built-in nodes run in C++ (KitTextureGraph); a mod adds a node as a COMPOSITE: a named subgraph of existing nodes
-- whose params are substituted where a param value is the string '$name' and whose inputs are '$in1', '$in2'.
-- Recipes render at build time into committed PNGs; the game only loads PNGs.
local M = { LAYER_SIZE = 512 }
local nodes = {}
local function err(errors, path, msg) errors[#errors + 1] = { path = path, message = msg } end
local sorted_keys = Std.sorted_keys
local function present(v) return v ~= nil and v ~= false end

function M.register_node(id, def)
    assert(type(id) == 'string' and id:match('^[%w_]+:[%w_]+$'), 'KitMaterials.register_node: id must look like mod:name')
    assert(type(def) == 'table' and type(def.params) == 'table', 'KitMaterials.register_node: def needs a params schema')
    assert(def.builtin == true or type(def.graph) == 'table', 'KitMaterials.register_node: a non-builtin node needs a graph')
    def.inputs = def.inputs or 0
    nodes[id] = def
end
function M.unregister_node(id) nodes[id] = nil end
function M.node(id) return nodes[id] end
function M.node_ids() return sorted_keys(nodes) end
-- ⚠ During Content.resolve a kind's get() refuses until EVERY kind has resolved, and the kits row validates inside
-- resolve. The kit_materials row resolves first, so its `_resolved_set` answers (pattern: part_defs.lua). The pcall
-- fallback below only applies before resolve (no resolved set yet), when get() may refuse.
function M.get(id)
    local C = rawget(_G, 'Content')
    local kind = C and C.kit_materials
    if not kind then return nil end
    local set = kind._resolved_set and kind._resolved_set() or nil
    if set then return set[id] end
    local ok, def = pcall(kind.get, id)
    return ok and def or nil
end

local function inputs_of(n)
    if type(n.inputs) == 'table' then return n.inputs end
    if n.input ~= nil then return { n.input } end
    return {}
end

local function check_graph(graph, path, errors)
    if type(graph) ~= 'table' or type(graph.nodes) ~= 'table' or next(graph.nodes) == nil then
        return err(errors, path .. '.nodes', 'needs at least one node')
    end
    for _, name in ipairs(sorted_keys(graph.nodes)) do
        local n, np = graph.nodes[name], path .. '.nodes.' .. name
        local def = type(n) == 'table' and nodes[n.node]
        if type(n) ~= 'table' then err(errors, np, 'expected an object')
        elseif not def then err(errors, np .. '.node', 'unknown node ' .. tostring(n.node))
        else
            KitSchema.check(def.params, n.params, np .. '.params', errors)
            local ins = inputs_of(n)
            if #ins ~= def.inputs then err(errors, np, ('takes %d input(s), got %d'):format(def.inputs, #ins)) end
            for i, x in ipairs(ins) do
                local ip = n.input ~= nil and np .. '.input' or np .. '.inputs[' .. i .. ']'
                if not graph.nodes[x] then err(errors, ip, 'no node ' .. tostring(x)) end
            end
        end
    end
    -- cycles
    local state = {}
    local function visit(name, trail)
        if state[name] == 'done' then return end
        if state[name] == 'open' then err(errors, path .. '.nodes.' .. name, 'cycle: ' .. trail .. ' -> ' .. name) return end
        state[name] = 'open'
        local n = graph.nodes[name]
        for _, x in ipairs(type(n) == 'table' and inputs_of(n) or {}) do if graph.nodes[x] then visit(x, trail .. ' -> ' .. name) end end
        state[name] = 'done'
    end
    for _, name in ipairs(sorted_keys(graph.nodes)) do visit(name, 'start') end
    local out = graph.output
    if type(out) ~= 'table' or type(out.albedo) ~= 'string' then err(errors, path .. '.output.albedo', 'required')
    else
        for _, ch in ipairs({ 'albedo', 'roughness' }) do
            if out[ch] ~= nil and not graph.nodes[out[ch]] then err(errors, path .. '.output.' .. ch, 'no node ' .. tostring(out[ch])) end
        end
    end
end

function M.validate(def)
    local errors = {}
    if type(def) ~= 'table' then err(errors, '', 'expected an object') return errors end
    for _, k in ipairs(sorted_keys(def)) do
        if not ({ format = 1, version = 1, id = 1, texel_density = 1, roughness = 1, emission = 1, opacity = 1, soft = 1, tint = 1, recipe = 1, image = 1,
                   roughness_image = 1, normal_image = 1, normal_strength = 1, outputs = 1, _source_mod = 1 })[k] then err(errors, tostring(k), 'unknown field') end
    end
    if def.format ~= 'kit_material' then err(errors, 'format', 'must be "kit_material"') end
    if def.version ~= 1 then err(errors, 'version', 'must be 1') end
    if type(def.id) ~= 'string' or not def.id:match('^[%w_]+:[%w_]+$') then err(errors, 'id', 'must look like mod:name') end
    if def.texel_density ~= nil then KitSchema.check_value({ type = 'int', min = 16, max = 4096 }, def.texel_density, 'texel_density', errors) end
    if def.roughness ~= nil then KitSchema.check_value({ type = 'number', min = 0, max = 1 }, def.roughness, 'roughness', errors) end
    if def.tint ~= nil then KitSchema.check_value({ type = 'color' }, def.tint, 'tint', errors) end
    if def.emission ~= nil then KitSchema.check_value({ type = 'number', min = 0, max = 16 }, def.emission, 'emission', errors) end
    -- ⚑ `opacity` (2026-10-27, greenhouse glass): below 1 the layer draws in the kit models' translucent surface.
    if def.opacity ~= nil then KitSchema.check_value({ type = 'number', min = 0.05, max = 1 }, def.opacity, 'opacity', errors) end
    -- ⚑ `soft` (0..1, 2026-11-19, dungeon light shafts): a translucent layer's faces fade at grazing angles, its flat caps
    -- hide, and it fades in from the floor and out with height: a volume of light or mist, not a hard glass cone.
    if def.soft ~= nil then KitSchema.check_value({ type = 'number', min = 0, max = 1 }, def.soft, 'soft', errors) end
    -- `normal_strength` (0..8, default 1) scales the normal map the runtime derives from the albedo (or `normal_image`,
    -- a tangent-space PNG in the OpenGL convention, green up); 0 = flat. docs/runtime.md "Normal maps".
    if def.normal_strength ~= nil then KitSchema.check_value({ type = 'number', min = 0, max = 8 }, def.normal_strength, 'normal_strength', errors) end
    local png = function(p, path) if not KitBash.safe_rel(p) or not p:match('%.png$') then err(errors, path, 'must be a mod-relative .png path') end end
    if present(def.normal_image) then png(def.normal_image, 'normal_image') end
    if present(def.recipe) == present(def.image) then err(errors, 'recipe', 'needs exactly one of recipe or image') return errors end
    if present(def.image) then
        png(def.image, 'image')
        if present(def.roughness_image) then png(def.roughness_image, 'roughness_image') end
        return errors
    end
    if type(def.recipe) ~= 'table' then err(errors, 'recipe', 'expected an object') return errors end
    check_graph(def.recipe, 'recipe', errors)
    local outs = present(def.outputs) and def.outputs or {}
    if type(outs) ~= 'table' then err(errors, 'outputs', 'expected an object') return errors end
    if outs.albedo == nil then err(errors, 'outputs.albedo', 'required') else png(outs.albedo, 'outputs.albedo') end
    local wants_r = type(def.recipe.output) == 'table' and def.recipe.output.roughness ~= nil
    if wants_r and outs.roughness == nil then err(errors, 'outputs.roughness', 'required when the recipe outputs roughness') end
    if outs.roughness ~= nil then png(outs.roughness, 'outputs.roughness') end
    if #errors == 0 then
        -- composites are only checked by expanding them: a broken one is caught at boot, not at build
        local ok, why = pcall(M.flatten, def.recipe)
        if not ok then err(errors, 'recipe', tostring(why)) end
    end
    return errors
end

local function subst(v, pm)
    if type(v) == 'string' and v:sub(1, 1) == '$' then return pm[v:sub(2)] end
    if type(v) == 'table' then local r = {} for k, x in pairs(v) do r[k] = subst(x, pm) end return r end
    return v
end

-- Expand `graph` into `flat` (built-in nodes only). Returns local name -> flat name.
local function expand(graph, prefix, outer, pm, flat, depth)
    if depth > 8 then error('composite nodes nest deeper than 8') end
    local map, open = {}, {}
    local function resolve(name)
        if map[name] then return map[name] end
        local i = type(name) == 'string' and name:match('^%$in(%d+)$')
        if i then return outer[tonumber(i)] end
        local n = graph.nodes[name]
        if not n then error('no node ' .. tostring(name)) end
        if open[name] then error('cycle at ' .. name) end
        open[name] = true
        local def = nodes[n.node]
        if not def then error('unknown node ' .. tostring(n.node)) end
        local ins = {}
        for k, x in ipairs(inputs_of(n)) do ins[k] = resolve(x) end
        local errs = {}
        local params = KitSchema.check(def.params, subst(n.params or {}, pm), prefix .. name, errs)
        if #errs > 0 then error(errs[1].path .. ': ' .. errs[1].message) end
        local flat_name
        if def.builtin then
            flat_name = prefix .. name
            flat[flat_name] = { node = n.node, params = params, inputs = ins }
        else
            local sub = expand(def.graph, prefix .. name .. '/', ins, params, flat, depth + 1)
            flat_name = sub[def.graph.output]
            if not flat_name then error(n.node .. ': graph output names no node ' .. tostring(def.graph.output)) end
        end
        open[name] = nil
        map[name] = flat_name
        return flat_name
    end
    for _, name in ipairs(sorted_keys(graph.nodes)) do resolve(name) end
    return map
end

-- recipe -> { nodes = { flat name = { node, params, inputs } }, order = { flat names, inputs first }, output }
function M.flatten(recipe)
    local flat = {}
    local map = expand(recipe, '', {}, {}, flat, 0)
    local order, done = {}, {}
    local function visit(name)
        if done[name] then return end
        done[name] = true
        for _, x in ipairs(flat[name].inputs) do visit(x) end
        order[#order + 1] = name
    end
    for _, name in ipairs(sorted_keys(flat)) do visit(name) end
    local output = {}
    for ch, name in pairs(recipe.output or {}) do output[ch] = map[name] end
    return { nodes = flat, order = order, output = output }
end

-- One row per enabled kit material, override order applied. Paths are mod-relative.
function M.catalog()
    local C = rawget(_G, 'Content')
    local all = C and C.kit_materials and C.kit_materials.all() or {}
    local rows = {}
    for _, def in pairs(all) do
        local outs = present(def.outputs) and def.outputs or {}
        rows[#rows + 1] = { id = def.id, mod = def._source_mod,
            albedo = present(def.image) and def.image or outs.albedo,
            roughness_map = present(def.roughness_image) and def.roughness_image or outs.roughness,
            roughness = def.roughness or 0.85, emission = def.emission or 0, opacity = def.opacity or 1, soft = def.soft or 0, tint = def.tint or '#ffffff',
            texel_density = def.texel_density or 256 }
    end
    table.sort(rows, function(a, b) return a.id < b.id end)
    return rows
end

function M.publish() blackboard.set('render.kit.materials', M.catalog()) end

-- The build tool's Lua half for a material file: -> { ok, errors, id, graph, outputs } or { ok, id, image }.
function M.cli_graph(text)
    local def, why = ContentJson.decode(text)
    if type(def) ~= 'table' then return { ok = false, errors = { { path = '', message = 'not JSON: ' .. tostring(why) } } } end
    local vok, errors = pcall(M.validate, def)
    if not vok then errors = { { path = '', message = tostring(errors) } } end
    if #errors > 0 then return { ok = false, errors = errors } end
    if present(def.image) then return { ok = true, errors = {}, id = def.id, image = def.image } end
    local ok, flat = pcall(M.flatten, def.recipe)
    if not ok then return { ok = false, errors = { { path = 'recipe', message = tostring(flat) } } } end
    return { ok = true, errors = {}, id = def.id, graph = flat, outputs = def.outputs }
end

function M.validate_set(set)
    for _, id in ipairs(sorted_keys(set)) do
        local ok, errors = pcall(M.validate, set[id])
        if not ok then errors = { { path = '', message = tostring(errors) } } end
        if #errors > 0 then
            log("[Content] dropped kit_material '" .. tostring(id) .. "': " .. errors[1].path .. ': ' .. errors[1].message)
            set[id] = nil
        end
    end
    return set
end

return M
