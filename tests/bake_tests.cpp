// bake_tests.cpp -- baked shading (core/bake.hpp): AO is deterministic, darker in a concave corner than on an open
// face, a joint between two copies of a piece gets the same AO on both sides (no dark line where pieces meet), joining
// faces stay open, and a built kit carries the bake into its GLB as COLOR_0.
#include "core/bake.hpp"
#include "core/glb_writer.hpp"
#include "tests/test_main.hpp"

#include <cmath>
#include <cstring>

using namespace kitbash;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";
using P3 = std::array<float, 3>;

// A quad a-b-c-d with outward normal n, wound counter-clockwise seen from outside.
void quad(Surface &s, P3 a, P3 b, P3 c, P3 d, P3 n) {
    const auto base = uint32_t(s.positions.size() / 3);
    for (const P3 &p : {a, b, c, d}) {
        s.positions.insert(s.positions.end(), p.begin(), p.end());
        s.normals.insert(s.normals.end(), n.begin(), n.end());
        s.uvs.insert(s.uvs.end(), {0, 0});
    }
    const float e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const float cx = e1[1] * e2[2] - e1[2] * e2[1], cy = e1[2] * e2[0] - e1[0] * e2[2], cz = e1[0] * e2[1] - e1[1] * e2[0];
    const bool ccw = cx * n[0] + cy * n[1] + cz * n[2] > 0;
    for (uint32_t i : ccw ? std::initializer_list<uint32_t>{0, 1, 2, 0, 2, 3} : std::initializer_list<uint32_t>{0, 2, 1, 0, 3, 2})
        s.indices.push_back(base + i);
}

void box(Surface &s, P3 lo, P3 hi) {
    const float x0 = lo[0], y0 = lo[1], z0 = lo[2], x1 = hi[0], y1 = hi[1], z1 = hi[2];
    quad(s, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0}, {-1, 0, 0});
    quad(s, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, {1, 0, 0});
    quad(s, {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, {0, -1, 0});
    quad(s, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {0, 1, 0});
    quad(s, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {0, 0, -1});
    quad(s, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {0, 0, 1});
}

// The baked value at the first vertex with this position and normal (NAN when there is none).
float at(const MeshData &m, P3 p, P3 n, bool sky = false) {
    for (const auto &s : m.surfaces)
        for (size_t v = 0; v * 3 < s.positions.size(); ++v)
            if (std::memcmp(&s.positions[v * 3], p.data(), 12) == 0 && std::memcmp(&s.normals[v * 3], n.data(), 12) == 0)
                return sky ? s.sky[v] : s.ao[v];
    return NAN;
}
} // namespace

int main() {
    // A floor with a wall standing on its z = 0 edge: the floor's corner on the wall line is a concave corner.
    MeshData corner;
    corner.surfaces.emplace_back();
    quad(corner.surfaces[0], {0, 0, 0}, {2, 0, 0}, {2, 0, 2}, {0, 0, 2}, {0, 1, 0});
    quad(corner.surfaces[0], {0, 0, 0}, {0, 2, 0}, {2, 2, 0}, {2, 0, 0}, {0, 0, 1});
    quad(corner.surfaces[0], {0, 1, 1}, {1, 1, 1}, {1, 1, 2}, {0, 1, 2}, {0, -1, 0});   // a ceiling tile, facing down
    MeshData again = corner;
    bake_shading(corner, {});
    bake_shading(again, {});
    CHECK(corner.surfaces[0].ao == again.surfaces[0].ao && corner.surfaces[0].sky == again.surfaces[0].sky,
          "two bakes of the same mesh give the same bits");
    const float in_corner = at(corner, {0, 0, 0}, {0, 1, 0}), open = at(corner, {2, 0, 2}, {0, 1, 0});
    std::printf("corner ao %.3f, open ao %.3f\n", in_corner, open);
    CHECK(in_corner < 0.75f && open > 0.97f, "the floor is darker in the corner against the wall than out in the open");
    const float sky_floor = at(corner, {2, 0, 2}, {0, 1, 0}, true), sky_wall = at(corner, {2, 2, 0}, {0, 0, 1}, true),
                sky_down = at(corner, {1, 1, 2}, {0, -1, 0}, true);
    std::printf("sky: open floor %.3f, wall top %.3f, facing down %.3f\n", sky_floor, sky_wall, sky_down);
    CHECK(sky_floor > 0.8f && sky_wall > 0.3f && sky_wall < 0.7f && sky_down == 0.0f,
          "sky: an open floor sees most of it, a wall about half, a face looking down none");

    // Two abutting walls: one piece x 0..1 with a buttress at its x = 0 end. Placed in a run, the buttress of the
    // next piece sits against this piece's x = 1 end, so both sides of the joint must bake the same.
    MeshData wall;
    wall.surfaces.emplace_back();
    box(wall.surfaces[0], {0, 0, 0.4f}, {1, 2, 0.6f});
    box(wall.surfaces[0], {0, 0, 0.2f}, {0.15f, 1, 0.4f});
    MeshData lone = wall;
    BakeOptions run;
    run.period_x = 1;
    bake_shading(wall, run);
    bake_shading(lone, {});
    const P3 face = {0, 0, -1};
    const float a0 = at(wall, {0, 0, 0.4f}, face), a1 = at(wall, {1, 0, 0.4f}, face);
    const float l0 = at(lone, {0, 0, 0.4f}, face), l1 = at(lone, {1, 0, 0.4f}, face);
    std::printf("joint ao: in a run %.3f | %.3f, baked alone %.3f | %.3f\n", a1, a0, l1, l0);
    CHECK(std::fabs(l1 - l0) > 0.1f, "baked alone, the two sides of the joint differ (the fixture can fail)");
    CHECK(std::fabs(a1 - a0) < 0.02f, "baked as a run, the joint has the same AO on both sides: no dark line");
    CHECK(at(wall, {0, 2, 0.6f}, {-1, 0, 0}) == 1.0f && at(wall, {1, 2, 0.6f}, {1, 0, 0}) == 1.0f,
          "the joining faces (the wall's ends on the joint planes) stay open");

    // A real kit: every vertex of every output carries the bake, and the GLB writes it as COLOR_0.
    auto b = Builder::open({CORE});
    CHECK(b, "the core catalog loads: " + b.error());
    if (!b) return kbtest::finish();
    const BakeOptions wo = bake_options(b->catalog().kits.at("core:wood_wall").def, "straight", b->catalog());
    CHECK(wo.period_x == 1 && wo.period_z == 1, "core:wood_wall (a core:wall instance) bakes as 1 m cells");
    auto built = b->build("core:wood_wall");
    CHECK(built && !built->empty(), "core:wood_wall builds: " + built.error());
    if (!built || built->empty()) return kbtest::finish();
    size_t bad = 0, dark = 0, lit = 0, verts = 0;
    for (const auto &s : built->front().surfaces) {
        const size_t nv = s.positions.size() / 3;
        if (s.ao.size() != nv || s.sky.size() != nv) bad += nv;
        for (size_t v = 0; v < s.ao.size(); ++v) {
            verts++;
            if (!(s.ao[v] >= 0 && s.ao[v] <= 1 && s.sky[v] >= 0 && s.sky[v] <= 1)) bad++;
            if (s.ao[v] < 0.8f) dark++;
            if (s.ao[v] > 0.95f) lit++;
        }
    }
    std::printf("wood_wall %s: %zu vertices, %zu with ao < 0.8\n", built->front().variant.c_str(), verts, dark);
    CHECK(verts > 0 && bad == 0, "every vertex has ao and sky in 0..1");
    // (many vertices are buried in overlapping parts -- a board sunk into a post -- so no share is asserted)
    CHECK(dark > 0 && lit > 0, "some vertices are occluded, some are open");
    auto glb = write_glb(built->front(), &b->catalog());
    CHECK(glb, "the wall writes a GLB");
    if (glb) {
        const std::string text(glb->begin(), glb->end());
        CHECK(text.find("\"COLOR_0\"") != std::string::npos, "the GLB carries COLOR_0");
    }
    return kbtest::finish();
}
