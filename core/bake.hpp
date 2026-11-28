// bake.hpp -- baked shading for one kit output: per-vertex ambient occlusion and sky visibility, from hemisphere rays
// cast against the output's own triangles (a small BVH). Deterministic: a fixed, trig-free ray set (an LCG on the unit
// sphere, normalised with sqrt only), and bake.cpp builds with -ffp-contract=off. The GLB writer stores the result as
// COLOR_0 = (ao, ao, ao, sky); the runtime's kit shader reads it (docs/runtime.md, docs/format.md "Baked shading").
#pragma once
#include "core/mesh.hpp"

#include <set>
#include <string>

namespace kitbash {

struct BakeOptions {
    int rays = 64;            // per vertex, flipped into the vertex's hemisphere
    float length = 0;         // the AO ray length in metres; 0 = 0.1 x the output's bounding diagonal, in [0.25, 1.5]
    float period_x = 0;       // > 0: the piece joins a copy of itself every period_x metres along x (and z): those
    float period_z = 0;       //   copies occlude too, so a joint gets the same AO on both sides, and the faces that
                              //   lie on a joint plane (x = 0 or period_x, facing along x) are joining faces: AO 1
    std::set<std::string> see_through;   // materials that cast no occlusion (glass, light shafts)
};

/// Fills every surface's `ao` and `sky` (one value per vertex, 0..1). ao: 1 = open, 0 = fully enclosed within the ray
/// length (cosine-weighted, distance falloff). sky: the cosine-weighted share of the sky the vertex sees past the whole
/// model (1 = an open up-facing face, ~0.5 an open wall, 0 under an eave or facing down).
void bake_shading(MeshData &mesh, const BakeOptions &opts);

/// The options for one output of a kit def: `modular` -> period_x = that piece's length (start_length / step /
/// end_length); `connections` or `template` (cell pieces: walls, fences, paths, joined tables) -> 1 m in x and z.
BakeOptions bake_options(const nlohmann::json &kit_def, const std::string &variant, const Catalog &catalog);

} // namespace kitbash
