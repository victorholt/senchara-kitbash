// lua_host.hpp -- the Lua state the builder runs in, and the host API it gets in place of senchara's game runtime.
//
// Globals the host defines before the builder loads (each replaces a senchara one; docs/LESSONS.md lists why):
//   log(msg)                 -- appended to LuaHost::log() (senchara: the engine's print/log).
//   ContentJson.decode(text) -> table | nil, why   -- nlohmann/json with senchara's null rules (catalog.hpp);
//                               integral numbers decode as Lua integers, like senchara's lib/json.lua.
//   kit_load(name)           -- runs builder file `name` (no ".lua") and returns its results (senchara: dofile).
//   Std.sorted_keys(t)       -- keys sorted by tostring (copied from senchara's lib/std.lua).
//   Content.kit_materials / Content.kit_pieces / Content.kits
//                            -- { _set, all(), get(id), _resolved_set() }: the catalog's defs, already resolved
//                               (senchara: the Content registry after Content.resolve).
// Not provided (only reached by code the library does not load or call): blackboard, hooks, mods, modfiles,
// Particles, ParticleValidate, JsonCanonical, EditorDocument, Basis, STRUCTURE_TYPES.
#pragma once
#include "core/catalog.hpp"
#include "core/result.hpp"

#include <memory>
#include <string>
#include <vector>

struct lua_State;

namespace kitbash {

class LuaHost {
public:
    /// A state with the host globals and the builder loaded. Empty `lua_dir` (shipping): the Lua embedded in the
    /// library at build time. A `lua_dir` (development): every builder file is read from `<lua_dir>/<name>.lua` on
    /// disk instead, so an edit takes effect without rebuilding the library.
    static Result<std::unique_ptr<LuaHost>> open(const std::string &lua_dir = "");
    ~LuaHost();
    LuaHost(const LuaHost &) = delete;
    LuaHost &operator=(const LuaHost &) = delete;

    /// Put the catalog's defs into Content, then resolve (drop invalid materials and pieces, each with a log line).
    Result<bool> load(const Catalog &catalog);

    /// Replace one kit's def in Content.kits (a styled build swaps the resolved def in, then the original back).
    void set_kit(const std::string &id, const nlohmann::json &def);

    lua_State *state() { return L_; }
    const std::vector<std::string> &log() const { return log_; }

private:
    LuaHost() = default;
    static int lua_log(lua_State *L);
    lua_State *L_ = nullptr;
    std::vector<std::string> log_;
};

/// Push `j` as a Lua value (objects -> string-keyed tables, arrays -> 1..n, integral numbers -> integers).
void push_json(lua_State *L, const nlohmann::json &j);

/// Call global table `module`'s function `fn` with one string argument under a traceback; leaves one result.
Result<bool> call(lua_State *L, const char *module, const char *fn, const std::string &arg);

} // namespace kitbash
