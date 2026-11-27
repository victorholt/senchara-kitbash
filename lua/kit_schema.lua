-- kit_schema.lua -- KitSchema: the param schema every kitbash primitive, generator and material node declares.
-- One schema drives validation, `describe`, the MCP tool schemas (S1c) and the editor inspector (S2).
-- A schema is { name = field }; field = { type, min, max, default, values (enum), of (list item field),
-- min_items, max_items, doc }. Types: number, int, bool, string, color ('#rrggbb'), enum, vec2, vec3, list.
-- check() never throws on bad params (a malformed schema is a programming error): it fills defaults and appends { path = 'a.b[2]', message = '...' } to `errors`.
local S = {}

local function is_num(v) return type(v) == 'number' and v == v and v ~= math.huge and v ~= -math.huge end
local function copy(v)
    if type(v) ~= 'table' then return v end
    local c = {}
    for k, x in pairs(v) do c[k] = copy(x) end
    return c
end
local function add(errors, path, message) errors[#errors + 1] = { path = path, message = message } end

function S.check_value(field, v, path, errors)
    local t = field.type
    if t == 'number' or t == 'int' then
        if not is_num(v) then return add(errors, path, 'expected a number') end
        if t == 'int' and v % 1 ~= 0 then return add(errors, path, 'expected a whole number') end
        if field.min and v < field.min then return add(errors, path, 'must be >= ' .. field.min) end
        if field.max and v > field.max then return add(errors, path, 'must be <= ' .. field.max) end
    elseif t == 'bool' then
        if type(v) ~= 'boolean' then return add(errors, path, 'expected true or false') end
    elseif t == 'string' then
        if type(v) ~= 'string' or v == '' then return add(errors, path, 'expected a non-empty string') end
    elseif t == 'color' then
        if type(v) ~= 'string' or not v:match('^#%x%x%x%x%x%x$') then return add(errors, path, 'expected a colour like #a57a4f') end
    elseif t == 'enum' then
        for _, x in ipairs(field.values) do if x == v then return end end
        return add(errors, path, 'expected one of ' .. table.concat(field.values, ', '))
    elseif t == 'vec2' or t == 'vec3' then
        local n = t == 'vec2' and 2 or 3
        if type(v) ~= 'table' or #v ~= n then return add(errors, path, 'expected ' .. n .. ' numbers') end
        for i = 1, n do
            if not is_num(v[i]) then return add(errors, path, 'expected ' .. n .. ' numbers') end
            if (field.min and v[i] < field.min) or (field.max and v[i] > field.max) then
                return add(errors, path, 'component ' .. i .. ' must be within ' .. tostring(field.min) .. '..' .. tostring(field.max))
            end
        end
    elseif t == 'list' then
        if type(v) ~= 'table' then return add(errors, path, 'expected a list') end
        if field.min_items and #v < field.min_items then return add(errors, path, 'needs at least ' .. field.min_items .. ' items') end
        if field.max_items and #v > field.max_items then return add(errors, path, 'allows at most ' .. field.max_items .. ' items') end
        for i, x in ipairs(v) do S.check_value(field.of, x, path .. '[' .. i .. ']', errors) end
    else
        return add(errors, path, 'schema has unknown type ' .. tostring(t))
    end
end

function S.check(schema, params, path, errors)
    local out = {}
    if params ~= nil and type(params) ~= 'table' then add(errors, path, 'expected an object') return out end
    params = params or {}
    local given = {}
    for k in pairs(params) do given[#given + 1] = k end
    table.sort(given, function(a, b) return tostring(a) < tostring(b) end)
    for _, k in ipairs(given) do
        if schema[k] == nil then add(errors, path .. '.' .. tostring(k), 'unknown parameter') end
    end
    local names = {}
    for k in pairs(schema) do names[#names + 1] = k end
    table.sort(names)
    for _, k in ipairs(names) do
        local f, v = schema[k], params[k]
        if v == nil then
            if f.default == nil then add(errors, path .. '.' .. k, 'required') else out[k] = copy(f.default) end
        else
            local before = #errors
            S.check_value(f, v, path .. '.' .. k, errors)
            if #errors == before then out[k] = v end
        end
    end
    return out
end

-- The schema as plain data (for describe and the MCP tool schemas).
function S.describe(schema)
    local out = {}
    for k, f in pairs(schema) do
        local d = {}
        for fk, fv in pairs(f) do if type(fv) ~= 'function' then d[fk] = fv end end
        out[k] = d
    end
    return out
end

return S
