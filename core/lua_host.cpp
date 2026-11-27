#include "core/lua_host.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

namespace kitbash {
bool embedded_lua(const char *name, const char **data, size_t *size);   // generated from lua/*.lua (CMakeLists.txt)

namespace {
// Std (senchara lib/std.lua, the one function the builder uses) and the Content registry's shape.
const char *PRELUDE = R"LUA(
Std = {}
function Std.sorted_keys(t)
    local out = {}
    for k in pairs(t) do out[#out + 1] = k end
    table.sort(out, function(a, b) return tostring(a) < tostring(b) end)
    return out
end
Content = {}
for _, kind in ipairs({ 'kit_materials', 'kit_pieces', 'kits' }) do
    local k = { _set = {} }
    function k.all() return k._set end
    function k.get(id) return k._set[id] end
    function k._resolved_set() return k._set end
    Content[kind] = k
end
)LUA";

int traceback(lua_State *L) {
    luaL_traceback(L, L, lua_tostring(L, 1), 1);
    return 1;
}

int json_decode(lua_State *L) {
    auto j = decode_json(luaL_checkstring(L, 1));
    if (!j) {
        lua_pushnil(L);
        lua_pushstring(L, j.error().c_str());
        return 2;
    }
    push_json(L, j.value());
    return 1;
}

// kit_load(name) -> the results of running builder file `name` (no ".lua"): the embedded copy, or with a lua_dir
// (upvalue 1, "" = none) `<lua_dir>/<name>.lua` from disk, so a modder iterates without rebuilding.
int kit_load(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    const char *dir = lua_tostring(L, lua_upvalueindex(1));
    int rc;
    if (dir && *dir) {
        const std::string file = std::string(dir) + "/" + name + ".lua";
        rc = luaL_loadfile(L, file.c_str());
    } else {
        const char *data = nullptr;
        size_t size = 0;
        if (!embedded_lua(name, &data, &size)) return luaL_error(L, "kit_load: no builder file %s", name);
        const std::string chunk = std::string("@lua/") + name + ".lua";
        rc = luaL_loadbuffer(L, data, size, chunk.c_str());
    }
    if (rc != LUA_OK) return lua_error(L);
    const int base = lua_gettop(L) - 1;   // below the chunk
    lua_call(L, 0, LUA_MULTRET);
    return lua_gettop(L) - base;
}

std::string top_string(lua_State *L, const char *fallback) {
    const char *s = lua_tostring(L, -1);
    return s ? s : fallback;
}

Result<bool> run(lua_State *L, int nargs, int nresults) {
    const int base = lua_gettop(L) - nargs;   // the function's slot
    lua_pushcfunction(L, traceback);
    lua_insert(L, base);
    const int rc = lua_pcall(L, nargs, nresults, base);
    lua_remove(L, base);
    if (rc != LUA_OK) {
        std::string why = top_string(L, "a Lua error");
        lua_pop(L, 1);
        return Result<bool>::fail(why);
    }
    return Result<bool>::ok(true);
}
} // namespace

void push_json(lua_State *L, const nlohmann::json &j) {
    switch (j.type()) {
    case nlohmann::json::value_t::object:
        lua_createtable(L, 0, int(j.size()));
        for (auto it = j.begin(); it != j.end(); ++it) {
            push_json(L, it.value());
            lua_setfield(L, -2, it.key().c_str());
        }
        break;
    case nlohmann::json::value_t::array: {
        lua_createtable(L, int(j.size()), 0);
        lua_Integer i = 1;
        for (const auto &x : j) { push_json(L, x); lua_rawseti(L, -2, i++); }
        break;
    }
    case nlohmann::json::value_t::string: {
        const auto &s = j.get_ref<const std::string &>();
        lua_pushlstring(L, s.data(), s.size());
        break;
    }
    case nlohmann::json::value_t::boolean: lua_pushboolean(L, j.get<bool>()); break;
    case nlohmann::json::value_t::number_integer: lua_pushinteger(L, j.get<lua_Integer>()); break;
    case nlohmann::json::value_t::number_unsigned: lua_pushinteger(L, lua_Integer(j.get<uint64_t>())); break;
    case nlohmann::json::value_t::number_float: lua_pushnumber(L, j.get<double>()); break;
    default: lua_pushnil(L); break;
    }
}

Result<bool> call(lua_State *L, const char *module, const char *fn, const std::string &arg) {
    lua_getglobal(L, module);
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return Result<bool>::fail(std::string("no Lua module ") + module); }
    lua_getfield(L, -1, fn);
    lua_remove(L, -2);
    lua_pushlstring(L, arg.data(), arg.size());
    return run(L, 1, 1);
}

int LuaHost::lua_log(lua_State *L) {
    auto *self = static_cast<LuaHost *>(lua_touserdata(L, lua_upvalueindex(1)));
    self->log_.emplace_back(luaL_tolstring(L, 1, nullptr));
    return 0;
}

Result<std::unique_ptr<LuaHost>> LuaHost::open(const std::string &lua_dir) {
    using R = Result<std::unique_ptr<LuaHost>>;
    std::unique_ptr<LuaHost> h(new LuaHost());
    h->L_ = luaL_newstate();
    if (!h->L_) return R::fail("cannot create a Lua state");
    lua_State *L = h->L_;
    luaL_openlibs(L);
    lua_pushlightuserdata(L, h.get());
    lua_pushcclosure(L, &LuaHost::lua_log, 1);
    lua_setglobal(L, "log");
    lua_newtable(L);
    lua_pushcfunction(L, json_decode);
    lua_setfield(L, -2, "decode");
    lua_setglobal(L, "ContentJson");
    lua_pushlstring(L, lua_dir.data(), lua_dir.size());
    lua_pushcclosure(L, kit_load, 1);
    lua_setglobal(L, "kit_load");
    if (luaL_loadstring(L, PRELUDE) != LUA_OK) return R::fail(top_string(L, "host prelude does not compile"));
    if (auto r = run(L, 0, 0); !r) return R::fail("host prelude: " + r.error());

    lua_getglobal(L, "kit_load");
    lua_pushstring(L, "kit_host");
    if (auto r = run(L, 1, 1); !r) return R::fail("loading the builder: " + r.error());
    lua_setglobal(L, "KitHost");
    return R::ok(std::move(h));
}

void LuaHost::set_kit(const std::string &id, const nlohmann::json &def) {
    lua_getglobal(L_, "Content");
    lua_getfield(L_, -1, "kits");
    lua_getfield(L_, -1, "_set");
    push_json(L_, def);
    lua_setfield(L_, -2, id.c_str());
    lua_pop(L_, 3);
}

LuaHost::~LuaHost() {
    if (L_) lua_close(L_);
}

Result<bool> LuaHost::load(const Catalog &catalog) {
    const std::pair<const char *, const std::map<std::string, CatalogEntry> *> kinds[] = {
        {"kit_materials", &catalog.materials}, {"kit_pieces", &catalog.pieces}, {"kits", &catalog.kits}};
    lua_getglobal(L_, "Content");
    for (const auto &[kind, store] : kinds) {
        lua_getfield(L_, -1, kind);
        lua_getfield(L_, -1, "_set");
        for (const auto &[id, e] : *store) {
            push_json(L_, e.def);
            lua_setfield(L_, -2, id.c_str());
        }
        lua_pop(L_, 2);
    }
    lua_pop(L_, 1);
    if (auto r = call(L_, "KitHost", "resolve", ""); !r) return r;
    lua_pop(L_, 1);
    return Result<bool>::ok(true);
}

} // namespace kitbash
