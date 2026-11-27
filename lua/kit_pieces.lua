-- kit_pieces.lua -- KitPieces: reusable sub-assemblies with sockets and categories (docs/modding/kitbash.md "Pieces").
-- A piece is DATA (Content kind `kit_pieces`, `<mod>/data/kit_pieces/*.json`, filter `kit_piece_types`): kit parts in
-- the piece's own frame, optional param schema substituted where a part value is the string '$name', and sockets.
-- A kit part `{ "piece": id, ... }` uses one; KitBash learns the `piece` field through register_part_kind (load_art.lua).
local P = {}
local FACINGS = { '+x', '-x', '+y', '-y', '+z', '-z' }
local FIELD_KEYS = { type = 1, min = 1, max = 1, default = 1, values = 1, of = 1, min_items = 1, max_items = 1, doc = 1 }
local TYPES = { number = 1, int = 1, bool = 1, string = 1, color = 1, enum = 1, vec2 = 1, vec3 = 1, list = 1 }
local pending -- the set being validated (or a caller's, via with_pieces): get() answers from it alone

local function err(errors, path, msg) errors[#errors + 1] = { path = path, message = msg } end
local sorted_keys = Std.sorted_keys

-- ⚠ Resolve-safe like KitMaterials.get: the kit_pieces row resolves before kits, so its `_resolved_set` answers.
function P.get(id)
    if pending then return pending[id] end
    local C = rawget(_G, 'Content')
    local kind = C and C.kit_pieces
    if not kind then return nil end
    local set = kind._resolved_set and kind._resolved_set() or nil
    if set then return set[id] end
    local ok, def = pcall(kind.get, id)
    return ok and def or nil
end

-- Run fn() with `set` ({ id = piece }) as the only pieces get() sees; for validation, tests and unsaved editor previews.
function P.with_pieces(set, fn, ...)
    local before = pending
    pending = set
    local res = table.pack(pcall(fn, ...))
    pending = before
    if not res[1] then error(res[2], 0) end
    return table.unpack(res, 2, res.n)
end

local function all()
    if pending then return pending end
    local C = rawget(_G, 'Content')
    local ok, set = pcall(function() return C.kit_pieces.all() end)
    return ok and type(set) == 'table' and set or {}
end

-- { { name = category, ids = { piece ids } } }, both sorted; a piece without a category is in 'Other'.
function P.categories()
    local by = {}
    for id, def in pairs(all()) do
        local name = type(def) == 'table' and type(def.category) == 'string' and def.category or 'Other'
        by[name] = by[name] or {}
        table.insert(by[name], id)
    end
    local out = {}
    for _, name in ipairs(sorted_keys(by)) do table.sort(by[name]) out[#out + 1] = { name = name, ids = by[name] } end
    return out
end

-- A socket coordinate that follows the piece's size: an expression over its params, terms joined by + / -, each
-- `[-]$name` (a number param) or a number, optionally `* k` / `/ k` (e.g. "-$length/2", "$cap_y+$cap_height").
-- -> number | nil, message
local NUM = '^(%d*%.?%d+)()'
local function expr(typed, pm)
    local s, col = typed:gsub('%s', ''), {}   -- col[i]: where the stripped text's i-th char sits in the text as typed
    for i in typed:gmatch('()%S') do col[#col + 1] = i end
    local total, pos = 0, 1
    if s == '' then return nil, 'empty expression' end
    while pos <= #s do
        local sign, c = 1, s:sub(pos, pos)
        if c == '+' or c == '-' then sign, pos = c == '-' and -1 or 1, pos + 1
        elseif pos > 1 then return nil, 'expected + or - at ' .. col[pos] end
        local name, after = s:match('^%$([%a_][%w_]*)()', pos)
        local v
        if name then
            v = pm[name]
            if type(v) ~= 'number' then return nil, 'no number param ' .. name end
        else
            v, after = s:match(NUM, pos)
            v = tonumber(v)
            if v == nil then return nil, 'expected $param or a number at ' .. (col[pos] or #typed + 1) end
        end
        pos = after
        while true do
            local op, k, nxt = s:match('^([%*/])(%d*%.?%d+)()', pos)
            if not op then break end
            k = tonumber(k)
            if op == '/' and k == 0 then return nil, 'division by zero' end
            v, pos = op == '*' and v * k or v / k, nxt
        end
        total = total + sign * v
    end
    return total
end

-- A socket `at` with its expression components resolved against `pm` (a piece's params), or nil after reporting
-- each bad component. Without `pm` (a kit's own sockets) it is returned as is.
local function resolve_at(at, pm, path, errors)
    if pm == nil or type(at) ~= 'table' then return at end
    local out, ok = {}, true
    for i, v in ipairs(at) do
        if type(v) == 'string' then
            local n, why = expr(v, pm)
            if n == nil then ok = false err(errors, path .. '[' .. i .. ']', why) end
            out[i] = n
        else out[i] = v end
    end
    return ok and out or nil
end

-- Sockets: { { id, at = vec3, facing = '+x'|'-x'|'+y'|'-y'|'+z'|'-z' } }. Shared with a kit's own `sockets`; a
-- piece passes its default params as `pm`, so expression components are checked by what they resolve to.
function P.check_sockets(list, path, errors, pm)
    if type(list) ~= 'table' then return err(errors, path, 'expected a list') end
    local ids = {}
    for i, s in ipairs(list) do
        local sp = path .. '[' .. i .. ']'
        if type(s) ~= 'table' then err(errors, sp, 'expected an object') else
            if type(s.id) ~= 'string' or s.id == '' then err(errors, sp .. '.id', 'required')
            elseif ids[s.id] then err(errors, sp .. '.id', 'duplicate socket id ' .. s.id)
            else ids[s.id] = true end
            local before = #errors
            local at = resolve_at(s.at, pm, sp .. '.at', errors)
            if #errors == before then KitSchema.check_value({ type = 'vec3' }, at, sp .. '.at', errors) end
            KitSchema.check_value({ type = 'enum', values = FACINGS }, s.facing, sp .. '.facing', errors)
            for _, k in ipairs(sorted_keys(s)) do
                if k ~= 'id' and k ~= 'at' and k ~= 'facing' then err(errors, sp .. '.' .. tostring(k), 'unknown field') end
            end
        end
    end
end

-- A param schema from mod data is untrusted (KitSchema assumes a well-formed one). Every param needs a default:
-- a piece must build with no params (the editor's asset dock shows it that way).
local function check_field(f, path, errors, needs_default)
    if type(f) ~= 'table' then return err(errors, path, 'expected an object') end
    for _, k in ipairs(sorted_keys(f)) do if not FIELD_KEYS[k] then err(errors, path .. '.' .. tostring(k), 'unknown field') end end
    if not TYPES[f.type] then return err(errors, path .. '.type', 'expected one of ' .. table.concat(sorted_keys(TYPES), ', ')) end
    for _, k in ipairs({ 'min', 'max', 'min_items', 'max_items' }) do
        if f[k] ~= nil and type(f[k]) ~= 'number' then return err(errors, path .. '.' .. k, 'expected a number') end
    end
    if f.type == 'enum' then
        if type(f.values) ~= 'table' or #f.values == 0 then return err(errors, path .. '.values', 'needs at least one value') end
        for i, v in ipairs(f.values) do if type(v) ~= 'string' then return err(errors, path .. '.values[' .. i .. ']', 'expected a string') end end
    end
    if f.type == 'list' then
        local before = #errors
        check_field(f.of, path .. '.of', errors, false)
        if #errors > before then return end
    end
    if f.default == nil then
        if needs_default then err(errors, path .. '.default', 'required (a piece builds with no params)') end
    else KitSchema.check_value(f, f.default, path .. '.default', errors) end
end

-- A param schema (a piece's or a kit template's `params`): every param named like an identifier, with a default.
-- -> false when it is not even an object.
function P.check_params(schema, path, errors)
    if type(schema) ~= 'table' then err(errors, path, 'expected an object') return false end
    for _, name in ipairs(sorted_keys(schema)) do
        if type(name) ~= 'string' or not name:match('^[%a_][%w_]*$') then err(errors, path .. '.' .. tostring(name), 'not a param name')
        else check_field(schema[name], path .. '.' .. name, errors, true) end
    end
    return true
end

-- A value '$name' is that param; any other string with a '$' is the arithmetic a socket coordinate takes (expr
-- above: "$height-$rail", "1-$jamb*2"), and one outside that grammar ("($a-$b)/2", "2*$x") is an error where it is.
local function subst(v, pm, path, errors)
    if type(v) == 'string' and v:find('$', 1, true) then
        local name = v:match('^%$([%a_][%w_]*)$')
        if name then
            if pm[name] == nil and errors then err(errors, path, 'no param ' .. name) end
            return pm[name]
        end
        local n, why = expr(v, pm)
        if n == nil and errors then err(errors, path, why) end
        return n
    end
    if type(v) ~= 'table' then return v end
    local r = {}
    for k, x in pairs(v) do r[k] = subst(x, pm, path .. (math.type(k) == 'integer' and '[' .. k .. ']' or '.' .. tostring(k)), errors) end
    return r
end
P.subst = subst

-- Piece references reachable from `def` through its parts: a cycle is reported at the top-level part leading to it.
local function check_cycles(def, errors)
    local open = { [def.id] = true }
    local function visit(d, trail, top)
        for i, p in ipairs(type(d) == 'table' and type(d.parts) == 'table' and d.parts or {}) do
            local ref = type(p) == 'table' and p.piece
            if type(ref) == 'string' then
                local at = top or i
                if open[ref] then err(errors, 'parts[' .. at .. '].piece', 'cycle: ' .. trail .. ' -> ' .. ref)
                else
                    open[ref] = true
                    visit(P.get(ref), trail .. ' -> ' .. ref, at)
                    open[ref] = nil
                end
            end
        end
    end
    visit(def, def.id, nil)
end

function P.validate(def)
    local errors = {}
    if type(def) ~= 'table' then err(errors, '', 'expected an object') return errors end
    for _, k in ipairs(sorted_keys(def)) do
        if not ({ format = 1, version = 1, id = 1, category = 1, label = 1, parts = 1, sockets = 1, params = 1, _source_mod = 1 })[k] then
            err(errors, tostring(k), 'unknown field')
        end
    end
    if def.format ~= 'kit_piece' then err(errors, 'format', 'must be "kit_piece"') end
    if def.version ~= 1 then err(errors, 'version', 'must be 1') end
    if type(def.id) ~= 'string' or not def.id:match('^[%w_]+:[%w_]+$') then err(errors, 'id', 'must look like mod:name') end
    for _, k in ipairs({ 'category', 'label' }) do
        if def[k] ~= nil then KitSchema.check_value({ type = 'string' }, def[k], k, errors) end
    end
    local schema = def.params
    if schema ~= nil and not P.check_params(schema, 'params', errors) then schema = nil end
    if type(def.parts) ~= 'table' or #def.parts == 0 then err(errors, 'parts', 'needs at least one part') return errors end
    for i, p in ipairs(def.parts) do -- a param picks values, never what a part is or its identity
        for _, f in ipairs({ 'id', 'primitive', 'piece', 'generator' }) do
            local v = type(p) == 'table' and p[f]
            if type(v) == 'string' and v:sub(1, 1) == '$' then err(errors, 'parts[' .. i .. '].' .. f, 'cannot be a $param') end
        end
    end
    if #errors > 0 then return errors end
    local defaults = KitSchema.check(schema or {}, nil, 'params', errors)
    if def.sockets ~= nil then P.check_sockets(def.sockets, 'sockets', errors, defaults) end
    local parts = subst(def.parts, defaults, 'parts', errors)
    if #errors > 0 then return errors end
    local ids = {}
    for i, p in ipairs(parts) do KitBash.check_part(p, 'parts[' .. i .. ']', errors, ids, true) end
    if #errors == 0 and type(def.id) == 'string' then check_cycles(def, errors) end
    return errors
end

-- Content.resolve hook: log and drop an invalid piece; repeat until stable, so a piece using a dropped one goes too.
function P.validate_set(set)
    local dropped = true
    while dropped do
        dropped = false
        for _, id in ipairs(sorted_keys(set)) do
            local ok, errors = pcall(P.with_pieces, set, P.validate, set[id])
            if not ok then errors = { { path = '', message = tostring(errors) } } end
            if #errors > 0 then
                log("[Content] dropped kit_piece '" .. tostring(id) .. "': " .. errors[1].path .. ': ' .. errors[1].message)
                set[id] = nil
                dropped = true
            end
        end
    end
    return set
end

-- The `piece` part kind KitBash checks a kit part through (registered in load_art.lua).
P.part_kind = {
    check = function(part, path, errors)
        local def = P.get(part.piece)
        if type(def) ~= 'table' then return err(errors, path .. '.piece', 'unknown piece ' .. tostring(part.piece)) end
        KitSchema.check(def.params or {}, part.params, path .. '.params', errors)
    end,
    -- -> the piece's parts with its params substituted (a fresh copy); KitBash places them in the reference's frame.
    expand = function(part, path, errors)
        local def = P.get(part.piece)
        if type(def) ~= 'table' then return err(errors, path .. '.piece', 'unknown piece ' .. tostring(part.piece)) end
        local params = KitSchema.check(def.params or {}, part.params, path .. '.params', errors)
        return subst(def.parts, params, path)
    end,
}

-- The piece's sockets in piece space for a part's `params` (defaults where absent or invalid): a copy with every
-- expression component resolved, or nil for an unknown piece. A component that cannot resolve becomes 0 (validation
-- has already dropped such a piece).
function P.sockets(id, params)
    local def = P.get(id)
    if type(def) ~= 'table' then return nil end
    local schema = type(def.params) == 'table' and def.params or {}
    local pm = KitSchema.check(schema, type(params) == 'table' and params or nil, 'params', {})
    for k, f in pairs(schema) do if pm[k] == nil and type(f) == 'table' then pm[k] = f.default end end
    local out = {}
    for i, s in ipairs(def.sockets or {}) do
        local at = resolve_at(s.at, pm, '', {}) or {}
        out[i] = { id = s.id, facing = s.facing, at = { at[1] or 0, at[2] or 0, at[3] or 0 } }
    end
    return out
end

return P
