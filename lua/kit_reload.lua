-- kit_reload.lua -- KitReload: the live reload of KITBASH defs (particles plan Task 3b, spec §2).
-- Modder contract: docs/modding/content-json.md "Live reload".
--
-- The `kit_materials`, `kit_pieces` and `kits` kind rows (content_kinds.lua) say `reload = true`. A material or piece
-- that a kit or piece still names is IN USE: an edit that fails validation, or a remove, keeps the old def until
-- restart (a kit would otherwise stop building). On `content_reloaded("kit_materials")` the render catalog
-- (`render.kit.materials`) is published again; the world's watcher (the C++ ContentWatch node) then rebuilds the shared
-- texture array and remounts kit models. A rewritten kit GLB needs nothing here: the watcher reports it in `glbs`.

local KitReload = {}

--- Does `t` (a def, walked deeply) hold the string `id` anywhere but its own top-level `id`?
local function names(t, id, top, seen)
    if seen[t] then return false end
    seen[t] = true
    for k, v in pairs(t) do
        if v == id and not (top and k == "id") then return true end
        if type(v) == "table" and names(v, id, false, seen) then return true end
    end
    return false
end

--- Is kit material or kit piece `id` named by any resolved kit or kit piece?
function KitReload.in_use(id)
    local C = rawget(_G, "Content")
    for _, kind in ipairs({ "kits", "kit_pieces" }) do
        local reg = C and C[kind]
        for _, def in pairs(reg and reg.all and reg.all() or {}) do
            if type(def) == "table" and names(def, id, true, {}) then return true end
        end
    end
    return false
end

--- Does `t` (walked deeply) hold any string in the set `want`?
local function holds(t, want, seen)
    if seen[t] then return false end
    seen[t] = true
    for _, v in pairs(t) do
        if type(v) == "string" and want[v] then return true end
        if type(v) == "table" and holds(v, want, seen) then return true end
    end
    return false
end

--- Is kit `id` DRAWN by a resolved structure or building def? (the `kits` kind row's in_use: an invalid edit or a
-- removed file keeps the old def, so the structures drawn from it keep their kit effects until restart.) A def draws
-- the kit when any of its strings (visual, visual_variants, visual_unpowered, connections ...) names an output as
-- "mod://<kit's source mod>/<path>" or "mod://<kit id's mod>/<path>" -- the two lookups ParticleMerge matches.
function KitReload.kit_in_use(id)
    local C = rawget(_G, "Content")
    local kit = C and C.kits and C.kits.get and C.kits.get(id)
    if type(kit) ~= "table" or type(kit.outputs) ~= "table" or type(id) ~= "string" then return false end
    local idmod = id:match("^([^:]+):")
    local srcmod = type(kit._source_mod) == "string" and kit._source_mod or idmod
    local want = {}
    for _, rel in pairs(kit.outputs) do
        if type(rel) == "string" then
            want["mod://" .. tostring(srcmod) .. "/" .. rel] = true
            want["mod://" .. tostring(idmod) .. "/" .. rel] = true
        end
    end
    for _, reg in ipairs({ rawget(_G, "STRUCTURE_TYPES"), rawget(_G, "BUILDING_TYPES") }) do
        for _, def in pairs(type(reg) == "table" and reg or {}) do
            if type(def) == "table" and holds(def, want, {}) then return true end
        end
    end
    return false
end

function KitReload.install()
    if KitReload._ref then hooks.off("content_reloaded", KitReload._ref) end
    KitReload._ref = hooks.on("content_reloaded", function(kind_name)
        if kind_name == "kit_materials" and KitMaterials then KitMaterials.publish() end
    end, 10)
end

return KitReload
