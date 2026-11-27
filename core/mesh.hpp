// mesh.hpp -- a kit built into meshes: one MeshData per kit output (variant), one Surface per (node, kit material).
// Kit space: metres, +Y up; a structure kit lies in its footprint [0,w] x [0,d]. Triangles are counter-clockwise seen
// from outside (glTF's front face). A surface's vertices are in kit space; its `node` (if any) is a named part that
// moves on its own (a door leaf), pivoted at MeshNode::pivot.
#pragma once
#include "core/catalog.hpp"
#include "core/lua_host.hpp"
#include "core/result.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace kitbash {

struct Surface {
    std::string material;   // a kit material id in the catalog
    std::string node;       // "" = the kit's main mesh
    std::vector<float> positions, normals, uvs;   // xyz, xyz, uv per vertex
    std::vector<uint32_t> indices;                // triangles
};

struct MeshNode {
    std::string name;
    float pivot[3] = {0, 0, 0};
};

struct MeshData {
    std::string kit_id, variant, output_path;   // output_path: the kit's `outputs[variant]`, mod-relative
    int triangles = 0;
    std::vector<Surface> surfaces;
    std::vector<MeshNode> nodes;
};

/// The catalog under `data_dirs` loaded into one Lua host; builds any of its kits. Open once, build many: loading the
/// catalog and the builder is the expensive part. One Builder per thread (its Lua state is not thread-safe); two
/// Builders on two threads are fine. `lua_dir`: see LuaHost::open ("" = the embedded Lua).
class Builder {
public:
    static Result<Builder> open(const std::vector<std::string> &data_dirs, const std::string &lua_dir = "");
    /// Every output of `kit_id` (a template has none). The error names the kit and each positioned problem.
    Result<std::vector<MeshData>> build(const std::string &kit_id);
    const Catalog &catalog() const { return catalog_; }
    const std::vector<std::string> &log() const { return host_->log(); }

private:
    Catalog catalog_;
    std::unique_ptr<LuaHost> host_;
};

/// One kit's `base` output (or its first, when it has no base). Loads the catalog and the builder afresh on every
/// call: for more than one build, open a Builder and call build() on it.
Result<MeshData> build_kit(const std::vector<std::string> &data_dirs, const std::string &kit_id,
                           const std::string &lua_dir = "");

} // namespace kitbash
