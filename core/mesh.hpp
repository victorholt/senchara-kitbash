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
    std::vector<float> ao, sky;                   // baked shading per vertex (core/bake.hpp); empty = not baked
};

struct MeshNode {
    std::string name;
    float pivot[3] = {0, 0, 0};
};

struct MeshData {
    std::string kit_id, variant, output_path;   // output_path: the kit's `outputs[variant]`, mod-relative
    std::string style;                          // the style pack it was built with ("" = none)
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
    /// `style_id`: the style pack that supplies the kit's abstract parts (core/styles.hpp); required when the kit
    /// needs_style(), ignored (but still checked to exist) when it does not.
    Result<std::vector<MeshData>> build(const std::string &kit_id, const std::string &style_id = "");
    /// True when `kit_id` has abstract parts or `{style}` outputs (false for an unknown id).
    bool needs_style(const std::string &kit_id) const;
    const Catalog &catalog() const { return catalog_; }
    const std::vector<std::string> &log() const { return host_->log(); }

private:
    Result<std::vector<MeshData>> build_resolved(const std::string &kit_id, const std::string &style_id);
    Catalog catalog_;
    std::unique_ptr<LuaHost> host_;
};

/// One kit's `base` output (or its first, when it has no base). Loads the catalog and the builder afresh on every
/// call: for more than one build, open a Builder and call build() on it.
Result<MeshData> build_kit(const std::vector<std::string> &data_dirs, const std::string &kit_id,
                           const std::string &lua_dir = "");

} // namespace kitbash
