#include "core/mesh.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
}

#include <algorithm>
#include <array>
#include <cstring>
#include <map>

namespace kitbash {
namespace {
std::string str_field(lua_State *L, int idx, const char *k) {
    lua_getfield(L, idx, k);
    std::string s = lua_type(L, -1) == LUA_TSTRING ? lua_tostring(L, -1) : "";
    lua_pop(L, 1);
    return s;
}

std::vector<float> floats(lua_State *L, int idx, const char *k) {
    std::vector<float> out;
    lua_getfield(L, idx, k);
    if (lua_istable(L, -1)) {
        const lua_Integer n = luaL_len(L, -1);
        out.reserve(size_t(n));
        for (lua_Integer i = 1; i <= n; ++i) {
            lua_rawgeti(L, -1, i);
            out.push_back(float(lua_tonumber(L, -1)));
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    return out;
}

// The Lua builder emits a triangle soup; weld exact duplicates (position, normal, uv) into indexed vertices.
void weld(Surface &s, const std::vector<float> &P, const std::vector<float> &N, const std::vector<float> &U) {
    std::map<std::array<float, 8>, uint32_t> seen;
    const size_t n = P.size() / 3;
    for (size_t i = 0; i < n; ++i) {
        const std::array<float, 8> key = {P[i * 3], P[i * 3 + 1], P[i * 3 + 2], N[i * 3], N[i * 3 + 1], N[i * 3 + 2],
                                          U[i * 2], U[i * 2 + 1]};
        auto [it, fresh] = seen.emplace(key, uint32_t(s.positions.size() / 3));
        if (fresh) {
            s.positions.insert(s.positions.end(), key.begin(), key.begin() + 3);
            s.normals.insert(s.normals.end(), key.begin() + 3, key.begin() + 6);
            s.uvs.insert(s.uvs.end(), key.begin() + 6, key.end());
        }
        s.indices.push_back(it->second);
    }
}

// errors = { { path, message } } at the top of the stack -> "kit <id>: path: message; ..."
std::string errors_of(lua_State *L, int idx, const std::string &id) {
    std::string out = "kit " + id + ":";
    lua_getfield(L, idx, "errors");
    const lua_Integer n = lua_istable(L, -1) ? luaL_len(L, -1) : 0;
    for (lua_Integer i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        const std::string path = str_field(L, -1, "path"), msg = str_field(L, -1, "message");
        out += (i > 1 ? "; " : " ") + (path.empty() ? msg : path + ": " + msg);
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return n ? out : out + " failed (no reason given)";
}
} // namespace

Result<Builder> Builder::open(const std::vector<std::string> &data_dirs) {
    auto cat = Catalog::load(data_dirs);
    if (!cat) return Result<Builder>::fail(cat.error());
    auto host = LuaHost::open();
    if (!host) return Result<Builder>::fail(host.error());
    if (auto r = host.value()->load(cat.value()); !r) return Result<Builder>::fail("resolving content: " + r.error());
    Builder b;
    b.catalog_ = std::move(cat.value());
    b.host_ = std::move(host.value());
    return Result<Builder>::ok(std::move(b));
}

Result<std::vector<MeshData>> Builder::build(const std::string &kit_id) {
    using R = Result<std::vector<MeshData>>;
    lua_State *L = host_->state();
    if (auto r = call(L, "KitHost", "build", kit_id); !r) return R::fail("kit " + kit_id + ": " + r.error());
    const int res = lua_gettop(L);
    lua_getfield(L, res, "ok");
    const bool ok = lua_toboolean(L, -1);
    lua_pop(L, 1);
    if (!ok) {
        std::string why = errors_of(L, res, kit_id);
        lua_settop(L, res - 1);
        return R::fail(why);
    }
    std::vector<MeshData> out;
    lua_getfield(L, res, "outputs");
    const lua_Integer n = luaL_len(L, -1);
    for (lua_Integer i = 1; i <= n; ++i) {
        lua_rawgeti(L, -1, i);
        const int o = lua_gettop(L);
        MeshData m;
        m.kit_id = kit_id;
        m.variant = str_field(L, o, "variant");
        m.output_path = str_field(L, o, "path");
        lua_getfield(L, o, "triangles");
        m.triangles = int(lua_tointeger(L, -1));
        lua_pop(L, 1);
        lua_getfield(L, o, "surfaces");
        const lua_Integer ns = luaL_len(L, -1);
        for (lua_Integer k = 1; k <= ns; ++k) {
            lua_rawgeti(L, -1, k);
            Surface s;
            s.material = str_field(L, -1, "material");
            s.node = str_field(L, -1, "node");
            weld(s, floats(L, -1, "positions"), floats(L, -1, "normals"), floats(L, -1, "uvs"));
            m.surfaces.push_back(std::move(s));
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        lua_getfield(L, o, "nodes");   // { name = { pivot = { x, y, z } } } | nil
        if (lua_istable(L, -1)) {
            lua_pushnil(L);
            while (lua_next(L, -2)) {
                MeshNode nd;
                nd.name = lua_tostring(L, -2);
                lua_getfield(L, -1, "pivot");
                const char *axes[3] = {"x", "y", "z"};
                for (int a = 0; a < 3; ++a) {
                    lua_getfield(L, -1, axes[a]);
                    nd.pivot[a] = float(lua_tonumber(L, -1));
                    lua_pop(L, 1);
                }
                lua_pop(L, 2);
                m.nodes.push_back(nd);
            }
        }
        lua_pop(L, 1);
        std::sort(m.nodes.begin(), m.nodes.end(), [](const MeshNode &a, const MeshNode &b) { return a.name < b.name; });
        out.push_back(std::move(m));
        lua_pop(L, 1);
    }
    lua_settop(L, res - 1);
    return R::ok(std::move(out));
}

Result<MeshData> build_kit(const std::vector<std::string> &data_dirs, const std::string &kit_id) {
    auto b = Builder::open(data_dirs);
    if (!b) return Result<MeshData>::fail(b.error());
    auto outs = b->build(kit_id);
    if (!outs) return Result<MeshData>::fail(outs.error());
    if (outs->empty()) return Result<MeshData>::fail("kit " + kit_id + ": has no outputs (a template builds nothing)");
    for (auto &m : outs.value()) {
        if (m.variant == "base") return Result<MeshData>::ok(std::move(m));
    }
    return Result<MeshData>::ok(std::move(outs->front()));
}

} // namespace kitbash
