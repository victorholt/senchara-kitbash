-- kit_edit_particles.lua -- the KitEdit particle ops (docs/modding/kitbash.md "Editing ops"; spec
-- 2026-10-22-kit-particles §7). Installed onto the KitEdit table by load_art.lua, after KitParticles. Same contract as
-- the part ops: take a kit, return a NEW kit or nil, { { path, message } }; the input is never mutated. An entry is
-- found by its name (KitParticles.name_of: `name`, else `id`). The result's `particles` are checked STRICT
-- (KitParticles.check: an unknown effect or condition is an error), so an op never hands back a kit the CLI refuses.
--   add_particle(kit, spec) -> kit, name        spec = { id, socket?, at?, when?, name?, enabled? }
--   move_particle(kit, name, delta, old_at?)    adds delta to `at`, numeric subtypes kept (the part `move` rule)
--   set_particle(kit, name, field, value)       id, socket, at, when, enabled, name; nil removes an optional field;
--                                               enabled = true REMOVES the key (a toggle off and on is byte-identical)
--   remove_particle(kit, name)                  the last entry removed drops the `particles` key
return function(E)
    local FIELDS = { id = 1, socket = 1, at = 1, when = 1, enabled = 1, name = 1 }

    local function fail(path, message) return nil, { { path = path, message = message } } end
    local function vec(t, old)
        old = old or {}
        return { E.clean(t[1], old[1]), E.clean(t[2], old[2]), E.clean(t[3], old[3]) }
    end
    local function is_vec(v)
        local errors = {}
        KitSchema.check_value({ type = 'vec3' }, v, 'delta', errors)
        return #errors == 0
    end
    local function find(kit, name)
        local list = type(kit) == 'table' and type(kit.particles) == 'table' and kit.particles or {}
        for i, a in ipairs(list) do if KitParticles.name_of(a) == name then return i end end
    end
    -- -> new kit, index, entry (the copy's), or nil, errors.
    local function edit(kit, name)
        local i = find(kit, name)
        if not i then return fail('particles', 'no particle ' .. tostring(name)) end
        local new = E.copy(kit)
        return new, i, new.particles[i]
    end
    local function checked(new)
        local errors = KitParticles.check(new, {}, { strict = true })
        if #errors > 0 then return nil, errors end
        return new
    end

    -- `base`, `base_2`, `base_3`…: unused by any entry's name.
    local function unique_name(kit, base)
        if not find(kit, base) then return base end
        local n = 2
        while find(kit, base .. '_' .. n) do n = n + 1 end
        return base .. '_' .. n
    end

    function E.add_particle(kit, spec)
        if type(spec) ~= 'table' then return fail('spec', 'expected an object') end
        if type(kit) ~= 'table' then return fail('', 'expected a kit') end
        if type(spec.id) ~= 'string' or spec.id == '' then return fail('id', 'required') end   -- never an entry named "nil"
        local a = E.copy(spec)
        local name = unique_name(kit, KitParticles.name_of(a) or tostring(a.id))
        if name ~= a.id then a.name = name else a.name = nil end
        if is_vec(a.at) then a.at = vec(a.at, a.at) end
        local new = E.copy(kit)
        if type(new.particles) ~= 'table' then
            local J = rawget(_G, 'JsonCanonical')
            new.particles = J and J.array() or {}
        end
        new.particles[#new.particles + 1] = a
        local res, errors = checked(new)
        if not res then return nil, errors end
        return res, name
    end

    function E.move_particle(kit, name, delta, old_at)
        if not is_vec(delta) then return fail('delta', 'expected 3 numbers') end
        local new, _, a = edit(kit, name)
        if not new then return nil, _ end
        local at = type(a.at) == 'table' and a.at or { 0, 0, 0 }
        a.at = vec({ (at[1] or 0) + delta[1], (at[2] or 0) + delta[2], (at[3] or 0) + delta[3] }, old_at or at)
        return checked(new)
    end

    function E.set_particle(kit, name, field, value)
        if not FIELDS[field] then return fail('field', 'unknown field ' .. tostring(field)) end
        local new, _, a = edit(kit, name)
        if not new then return nil, _ end
        if field == 'enabled' and value == true then value = nil end
        if field == 'at' and is_vec(value) then value = vec(value, a.at) end
        a[field] = E.copy(value)
        return checked(new)
    end

    function E.remove_particle(kit, name)
        local new, i = edit(kit, name)
        if not new then return nil, i end
        table.remove(new.particles, i)
        if #new.particles == 0 then new.particles = nil end
        return new
    end
end
