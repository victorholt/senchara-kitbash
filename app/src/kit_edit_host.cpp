// kit_edit_host.cpp -- KitEditHost (KitEdit ops, validate, schemas, bounds through Lua) and KitDoc (one kit file).
#include "kit_edit_host.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

#include <fstream>
#include <sstream>

namespace kitbash_app {

namespace {
// The app's Lua half: senchara's `kit.edit` op table (docs/modding/editor-agents.md there: ops by name with named
// args), validate, the schema rows the inspector shows, part bounds and the palette. JSON shapes ride on two
// metatables (KitApp.ARRAY / KitApp.OBJECT) that KitEdit.copy keeps, so an empty list stays a list.
const char *APP_LUA = R"LUA(
KitEdit = kit_load('kit_edit')
kit_load('kit_edit_instance')(KitEdit)
local A = { ARRAY = {}, OBJECT = {} }
KitApp = A
local OPS = {
    add_part = { 'spec' }, move = { 'id', 'delta', 'old_at' }, set_transform = { 'id', 'at', 'rot' },
    rotate = { 'id', 'axis', 'degrees' }, mirror = { 'id', 'axis' }, duplicate = { 'id' }, remove = { 'id' },
    set_material = { 'id', 'material' }, set_param = { 'id', 'key', 'value' },
    set_instance_param = { 'key', 'value' }, snap_to_socket = { 'id', 'socket', 'target_id', 'target_socket' },
}
A.OPS = OPS
local function names()
    local out = {}
    for k in pairs(OPS) do out[#out + 1] = k end
    table.sort(out)
    return setmetatable(out, A.ARRAY)
end
local function errs(list) return setmetatable(list or {}, A.ARRAY) end
local function validate(kit)
    local ok, e = pcall(KitBash.validate, kit)
    if not ok then return errs({ { path = '', message = tostring(e) } }) end
    return errs(e)
end
function A.validate(a) return validate(a.kit) end
function A.apply(a)
    local kit, added = a.kit, nil
    for i, op in ipairs(a.ops or {}) do
        local name = type(op) == 'table' and op.op or nil
        local params = OPS[name]
        local where = 'ops[' .. i .. '] ' .. tostring(name) .. ': '
        if not params then
            return { ok = false, errors = errs({ { path = 'ops[' .. i .. '].op', message = 'unknown op ' .. tostring(name) } }) }
        end
        local args = {}
        for j, p in ipairs(params) do args[j] = op[p] end
        local res, e = KitEdit[name](kit, table.unpack(args, 1, #params))
        if not res then
            for _, x in ipairs(e or {}) do x.message = where .. tostring(x.message) end
            return { ok = false, errors = errs(e or { { path = '', message = where .. 'refused' } }) }
        end
        kit = res
        if type(e) == 'string' then added = e end   -- add_part / duplicate / mirror return the new id
    end
    local e = validate(kit)
    if #e > 0 then return { ok = false, errors = e } end
    return { ok = true, errors = errs(), kit = kit, added = added }
end
local function schema_of(part)
    local d
    if part.primitive then d = KitBash.primitive(part.primitive)
    elseif part.generator then d = KitBash.generator(part.generator)
    elseif part.piece then d = KitPieces.get(part.piece) end
    return setmetatable(KitSchema.describe(d and d.params or {}), A.OBJECT)
end
function A.part_schema(a) return schema_of(a.part) end
function A.template_schema(a)
    local t = type(a.kit.template) == 'string' and KitTemplates.get(a.kit.template) or nil
    return setmetatable(KitSchema.describe(t and t.params or {}), A.OBJECT)
end
function A.part_bounds(a)
    local ok, b = pcall(KitBash.part_bounds, a.kit, a.variant ~= '' and a.variant or nil)
    local out = setmetatable({}, A.OBJECT)
    for id, x in pairs(ok and b or {}) do
        out[id] = { min = setmetatable({ x.min.x, x.min.y, x.min.z }, A.ARRAY),
                    max = setmetatable({ x.max.x, x.max.y, x.max.z }, A.ARRAY) }
    end
    return out
end
function A.describe()
    local function kind(k)
        local out = setmetatable({}, A.OBJECT)
        for _, id in ipairs(KitBash.ids(k)) do
            local d = k == 'generator' and KitBash.generator(id) or KitBash.primitive(id)
            out[id] = setmetatable(KitSchema.describe(d.params or {}), A.OBJECT)
        end
        return out
    end
    local function ids(set)
        local out = {}
        for id in pairs(set) do out[#out + 1] = id end
        table.sort(out)
        return setmetatable(out, A.ARRAY)
    end
    return { primitives = kind('primitive'), generators = kind('generator'), pieces = ids(Content.kit_pieces._set),
             materials = ids(Content.kit_materials._set), edit_ops = names() }
end
)LUA";

void push(lua_State *L, const json &j) {
    switch (j.type()) {
    case json::value_t::boolean: lua_pushboolean(L, j.get<bool>()); break;
    case json::value_t::number_integer: lua_pushinteger(L, j.get<int64_t>()); break;
    case json::value_t::number_unsigned: lua_pushinteger(L, (lua_Integer)j.get<uint64_t>()); break;
    case json::value_t::number_float: lua_pushnumber(L, j.get<double>()); break;
    case json::value_t::string: lua_pushlstring(L, j.get_ref<const std::string &>().data(), j.get_ref<const std::string &>().size()); break;
    case json::value_t::array:
    case json::value_t::object: {
        const bool arr = j.is_array();
        lua_createtable(L, arr ? (int)j.size() : 0, arr ? 0 : (int)j.size());
        lua_Integer i = 1;
        for (auto it = j.begin(); it != j.end(); ++it) {
            if (it->is_null()) { ++i; continue; }   // an object's null = absent (senchara's rule); arrays have none
            push(L, *it);
            if (arr) lua_rawseti(L, -2, i++);
            else lua_setfield(L, -2, it.key().c_str());
        }
        lua_getglobal(L, "KitApp");
        lua_getfield(L, -1, arr ? "ARRAY" : "OBJECT");
        lua_remove(L, -2);
        lua_setmetatable(L, -2);
        break;
    }
    default: lua_pushnil(L);
    }
}

json pull(lua_State *L, int idx, int depth = 0) {
    idx = lua_absindex(L, idx);
    switch (lua_type(L, idx)) {
    case LUA_TBOOLEAN: return bool(lua_toboolean(L, idx));
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) return (int64_t)lua_tointeger(L, idx);
        return lua_tonumber(L, idx);
    case LUA_TSTRING: {
        size_t n = 0;
        const char *s = lua_tolstring(L, idx, &n);
        return std::string(s, n);
    }
    case LUA_TTABLE: {
        if (depth > 64) return nullptr;
        // the shape: a mark (KitApp.ARRAY / OBJECT), else a non-empty sequence is a list
        bool arr = lua_rawlen(L, idx) > 0;
        if (lua_getmetatable(L, idx)) {
            lua_getglobal(L, "KitApp");
            lua_getfield(L, -1, "ARRAY");
            if (lua_rawequal(L, -1, -3)) arr = true;
            lua_pop(L, 1);
            lua_getfield(L, -1, "OBJECT");
            if (lua_rawequal(L, -1, -3)) arr = false;
            lua_pop(L, 3);
        }
        if (arr) {
            json out = json::array();
            const lua_Integer n = (lua_Integer)lua_rawlen(L, idx);
            for (lua_Integer i = 1; i <= n; ++i) {
                lua_rawgeti(L, idx, i);
                out.push_back(pull(L, -1, depth + 1));
                lua_pop(L, 1);
            }
            return out;
        }
        json out = json::object();
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            lua_pushvalue(L, -2);   // a copy of the key: lua_tostring on a number key would confuse lua_next
            const char *k = lua_tostring(L, -1);
            if (k) out[k] = pull(L, -2, depth + 1);
            lua_pop(L, 2);
        }
        return out;
    }
    default: return nullptr;
    }
}

int traceback(lua_State *L) {
    luaL_traceback(L, L, lua_tostring(L, 1), 1);
    return 1;
}

json failed(const std::string &why) {
    return {{"ok", false}, {"errors", json::array({{{"path", ""}, {"message", why}}})}};
}
} // namespace

std::string canonical(const json &doc) { return doc.dump(2) + "\n"; }

kitbash::Result<std::unique_ptr<KitEditHost>> KitEditHost::open(const kitbash::Catalog &catalog) {
    using R = kitbash::Result<std::unique_ptr<KitEditHost>>;
    auto host = kitbash::LuaHost::open();
    if (!host) return R::fail(host.error());
    std::unique_ptr<KitEditHost> h(new KitEditHost());
    h->host_ = std::move(host.value());
    if (auto r = h->host_->load(catalog); !r) return R::fail(r.error());
    lua_State *L = h->host_->state();
    if (luaL_loadstring(L, APP_LUA) != LUA_OK || lua_pcall(L, 0, 0, 0) != LUA_OK) {
        const std::string why = lua_tostring(L, -1) ? lua_tostring(L, -1) : "the app's Lua did not load";
        lua_pop(L, 1);
        return R::fail(why);
    }
    return R::ok(std::move(h));
}

json KitEditHost::call(const char *fn, const json &arg) {
    lua_State *L = host_->state();
    const int top = lua_gettop(L);
    lua_pushcfunction(L, traceback);
    lua_getglobal(L, "KitApp");
    lua_getfield(L, -1, fn);
    lua_remove(L, -2);
    push(L, arg);
    json out;
    if (lua_pcall(L, 1, 1, top + 1) != LUA_OK) out = failed(lua_tostring(L, -1) ? lua_tostring(L, -1) : "a Lua error");
    else out = pull(L, -1);
    lua_settop(L, top);
    return out;
}

json KitEditHost::apply(const json &kit, const json &ops) {
    if (!ops.is_array()) return failed("ops: expected a list");
    json r = call("apply", {{"kit", kit}, {"ops", ops}});
    if (!r.is_object()) return failed("apply gave no answer");
    return r;
}
json KitEditHost::validate(const json &kit) {
    json r = call("validate", {{"kit", kit}});
    if (r.is_object() && r.contains("errors")) return r["errors"];   // a Lua error
    return r.is_array() ? r : json::array();
}
json KitEditHost::part_schema(const json &part) { return call("part_schema", {{"part", part}}); }
json KitEditHost::template_schema(const json &kit) { return call("template_schema", {{"kit", kit}}); }
json KitEditHost::part_bounds(const json &kit, const std::string &variant) {
    return call("part_bounds", {{"kit", kit}, {"variant", variant}});
}
json KitEditHost::describe() { return call("describe", json::object()); }

kitbash::Result<KitDoc> KitDoc::load(const std::string &id, const std::string &file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return kitbash::Result<KitDoc>::fail("cannot read " + file);
    std::stringstream ss;
    ss << in.rdbuf();
    KitDoc d;
    d.id = id;
    d.file = file;
    d.saved = ss.str();
    d.doc = json::parse(d.saved, nullptr, false);
    if (d.doc.is_discarded() || !d.doc.is_object()) return kitbash::Result<KitDoc>::fail(file + ": not a JSON object");
    d.saved_doc = canonical(d.doc);
    return kitbash::Result<KitDoc>::ok(std::move(d));
}

void KitDoc::commit(json next) {
    undo.push_back(std::move(doc));
    doc = std::move(next);
    redo.clear();
}

kitbash::Result<bool> KitDoc::save(const std::string &out) {
    const std::string path = out.empty() ? file : out;
    const std::string text = canonical(doc);
    {
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (!f || !(f << text) || !f.flush()) return kitbash::Result<bool>::fail("cannot write " + path);
    }
    if (out.empty()) saved = saved_doc = text;
    return kitbash::Result<bool>::ok(true);
}

} // namespace kitbash_app
