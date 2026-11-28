// glb_writer.hpp -- one kit output (MeshData) -> a binary glTF 2.0 (GLB), engine-free. The format of senchara's
// KitGlb (scene "kit_root" > "kit" + one node per named part), written directly instead of through Godot:
//   - one mesh per node ("kit" = the main one), one primitive per kit material in it;
//   - each primitive and its material carry `extras.kit_material` = the id (glTF names lose ':' in a round trip);
//   - NO images, textures or samplers: a kit material's pixels live in its PNG, once (docs/LESSONS.md);
//   - a material's flat baseColorFactor is the kit material's `tint` and its roughness the kit material's;
//   - a named node ("door_leaf") sits at its pivot, its vertices moved by -pivot, so it turns about its hinge;
//   - triangles stay counter-clockwise (glTF's front face), as the Lua builder emits them;
//   - a baked surface (core/bake.hpp) adds COLOR_0 = (ao, ao, ao, sky), FLOAT VEC4.
#pragma once
#include "core/catalog.hpp"
#include "core/mesh.hpp"
#include "core/result.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace kitbash {

/// `catalog` gives each material's roughness and tint (an id it lacks gets the defaults 0.85 / white).
Result<std::vector<uint8_t>> write_glb(const MeshData &mesh, const Catalog *catalog = nullptr);
/// The same, written to `path` (its directory made).
Result<bool> write_glb_file(const MeshData &mesh, const std::string &path, const Catalog *catalog = nullptr);

} // namespace kitbash
