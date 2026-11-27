-- kit_edit_instance.lua -- the KitEdit op on a kit INSTANCE (docs/modding/kitbash.md "Kit templates"; spec
-- 2026-10-23-kit-instance-params). Installed onto the KitEdit table by load_art.lua, after KitTemplates. Same contract
-- as the part ops: take a kit, return a NEW kit or nil, { { path, message } }; the input is never mutated.
--   set_instance_param(kit, key, value)   value checked against the template's param schema; nil removes the key
--                                         (the instance falls back to the template default); a whole number keeps
--                                         the numeric subtype of the value it replaces (KitEdit.clean)
return function(E)
    local function fail(path, message) return nil, { { path = path, message = message } } end

    function E.set_instance_param(kit, key, value)
        if type(kit) ~= 'table' or type(kit.template) ~= 'string' then return fail('template', 'not a kit instance') end
        local tpl = KitTemplates.get(kit.template)
        if type(tpl) ~= 'table' or tpl.template ~= nil or type(tpl.params) ~= 'table' then
            return fail('template', 'no template ' .. kit.template)
        end
        local field = type(key) == 'string' and tpl.params[key] or nil
        if type(field) ~= 'table' then return fail('params.' .. tostring(key), 'unknown parameter') end
        local given = type(kit.params) == 'table' and kit.params[key] or nil
        local new = E.copy(kit)
        if value == nil then
            if type(new.params) == 'table' then new.params[key] = nil end
            if type(new.params) == 'table' and next(new.params) == nil then new.params = nil end
            return new
        end
        if math.type(value) then value = E.clean(value, given ~= nil and given or field.default) end
        local errors = {}
        KitSchema.check_value(field, value, 'params.' .. key, errors)
        if #errors > 0 then return nil, errors end
        new.params = type(new.params) == 'table' and new.params or {}
        new.params[key] = E.copy(value)
        return new
    end
end
