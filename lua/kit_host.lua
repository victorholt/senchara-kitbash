-- kit_host.lua -- the library's Lua half: what senchara's boot (load_art.lua) and Content did for the builder.
-- core/lua_host.cpp defines the host globals first (log, ContentJson.decode, Std, Content -- docs/LESSONS.md), then
-- runs this file through kit_load. kit_load(name) runs builder file `name` (the library's embedded copy, or the
-- lua_dir override's file on disk) and returns its results. Never throws from H.build: errors come back positioned.
local H = {}

-- senchara's load order (load_art.lua): math and schema first, KitMaterials before KitBash, KitPieces after it.
-- Not loaded: kit_edit*, kit_particles, kit_reload (editor and live-reload code; see docs/LESSONS.md).
for _, e in ipairs({ { 'KitMath', 'kit_math' }, { 'KitSchema', 'kit_schema' }, { 'KitMesh', 'kit_mesh' },
        { 'KitMaterials', 'kit_materials' }, { 'KitBash', 'kitbash' }, { 'KitPieces', 'kit_pieces' },
        { 'KitTemplates', 'kit_templates' } }) do
    _G[e[1]] = kit_load(e[2])
end
KitBash.register_part_kind('piece', KitPieces.part_kind)
kit_load('kit_material_nodes')(KitMaterials)
kit_load('kit_primitives')(KitBash)
kit_load('kit_generators')(KitBash)
kit_load('kit_generators_stone')(KitBash)

-- Content.resolve's part for the kit kinds: materials, then pieces (each drops an invalid def with a log line). Kits
-- are not dropped here: H.build validates the one asked for, so its own errors are what the caller sees.
function H.resolve()
    KitMaterials.validate_set(Content.kit_materials._set)
    KitPieces.validate_set(Content.kit_pieces._set)
end

local function failed(errors) return { ok = false, errors = errors } end

-- kit id -> { ok, errors = { { path, message } }, outputs = { { variant, path, surfaces, triangles, nodes } } }
-- A template (no outputs) validates every variant's mesh and builds nothing; its instances build.
function H.build(id)
    local kit = Content.kits._set[id]
    if kit == nil then return failed({ { path = '', message = 'unknown kit ' .. tostring(id) } }) end
    local has_outputs = type(kit.outputs) == 'table' and next(kit.outputs) ~= nil
    -- with outputs the geometry pass runs once, below (K.validate's own would mesh every output a second time)
    local ok, errors = pcall(KitBash.validate, kit, has_outputs and { mesh = false } or nil)
    if not ok then return failed({ { path = '', message = tostring(errors) } }) end
    if #errors > 0 then return failed(errors) end
    local outputs = {}
    for _, name in ipairs(Std.sorted_keys(kit.outputs or {})) do
        local mok, res, merrs = pcall(KitBash.mesh, kit, name)
        if not mok then return failed({ { path = 'outputs.' .. name, message = tostring(res) } }) end
        if not res then return failed(merrs) end
        if res.triangles > KitBash.TRIANGLE_BUDGET then
            return failed({ { path = 'outputs.' .. name,
                message = ('has %d triangles; the budget is %d'):format(res.triangles, KitBash.TRIANGLE_BUDGET) } })
        end
        outputs[#outputs + 1] = { variant = name, path = kit.outputs[name], surfaces = res.surfaces,
            triangles = res.triangles, nodes = res.nodes }
    end
    return { ok = true, errors = {}, outputs = outputs }
end

return H
