// builder_tests.cpp -- the Lua builder, hosted: core's basic wall builds through the library and lands where a
// structure model must (its footprint), every surface names a catalog material, and a bad id is an error, not a crash.
#include "core/mesh.hpp"
#include "tests/test_main.hpp"

#include <algorithm>
#include <cfloat>

using namespace kitbash;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";

struct Box { float lo[3] = {FLT_MAX, FLT_MAX, FLT_MAX}, hi[3] = {-FLT_MAX, -FLT_MAX, -FLT_MAX}; };
Box bounds(const MeshData &m) {
    Box b;
    for (const auto &s : m.surfaces) {
        for (size_t i = 0; i + 2 < s.positions.size(); i += 3) {
            for (int a = 0; a < 3; ++a) {
                b.lo[a] = std::min(b.lo[a], s.positions[i + a]);
                b.hi[a] = std::max(b.hi[a], s.positions[i + a]);
            }
        }
    }
    return b;
}

const MeshData *variant(const std::vector<MeshData> &outs, const std::string &name) {
    for (const auto &m : outs) if (m.variant == name) return &m;
    return nullptr;
}
} // namespace

int main() {
    auto b = Builder::open({CORE});
    CHECK(b, "the core catalog loads: " + b.error());
    if (!b) return kbtest::finish();
    CHECK(b->catalog().kits.size() > 0 && b->catalog().materials.size() > 0, "the catalog has kits and materials");
    for (const auto &line : b->log()) std::printf("log: %s\n", line.c_str());
    CHECK(b->log().empty(), "no material or piece is dropped at resolve");

    // core:wall is the wall template (no outputs); core:wood_wall is its plain instance -- the basic wall.
    auto tpl = b->build("core:wall");
    CHECK(tpl && tpl->empty(), "the core:wall template validates and builds nothing: " + tpl.error());

    auto wall = b->build("core:wood_wall");
    CHECK(wall, "core:wood_wall builds: " + wall.error());
    if (wall) {
        CHECK(!wall->empty(), "core:wood_wall has outputs");
        for (const auto &m : wall.value()) {
            CHECK(m.triangles > 0 && m.triangles <= 4000, m.variant + ": triangles in (0, 4000]");
            size_t idx = 0;
            for (const auto &s : m.surfaces) {
                CHECK(b->catalog().materials.count(s.material), m.variant + ": material " + s.material + " is in the catalog");
                CHECK(!s.indices.empty() && s.indices.size() % 3 == 0, m.variant + ": surface has whole triangles");
                CHECK(s.normals.size() == s.positions.size() && s.uvs.size() / 2 == s.positions.size() / 3,
                      m.variant + ": one normal and uv per vertex");
                idx += s.indices.size();
            }
            CHECK(int(idx / 3) == m.triangles, m.variant + ": surface triangles add up to the builder's count");
        }
        // the straight piece is one cell: footprint [0,1] x [0,1], y from the ground up (+-1 cm)
        const MeshData *straight = variant(wall.value(), "straight");
        CHECK(straight != nullptr, "core:wood_wall has a straight output");
        if (straight) {
            const Box bx = bounds(*straight);
            std::printf("straight bounds x %.3f..%.3f y %.3f..%.3f z %.3f..%.3f\n", bx.lo[0], bx.hi[0], bx.lo[1], bx.hi[1],
                        bx.lo[2], bx.hi[2]);
            CHECK(bx.lo[0] >= -0.01f && bx.hi[0] <= 1.01f && bx.lo[2] >= -0.01f && bx.hi[2] <= 1.01f,
                  "the straight wall lies inside its footprint [0,1] x [0,1]");
            // y: the footing stones wobble, which moves a vertex by up to its amount (1.3 cm here)
            CHECK(bx.lo[1] >= -0.02f && bx.hi[1] > 1.0f, "the wall stands on y = 0");
        }
    }

    auto missing = build_kit({CORE}, "core:no_such_kit");
    CHECK(!missing && missing.error().find("unknown kit core:no_such_kit") != std::string::npos,
          "a missing kit id is a named error: " + missing.error());
    auto nodir = build_kit({CORE + "/nope"}, "core:wood_wall");
    CHECK(!nodir && nodir.error().find("no data dir") != std::string::npos, "a missing data dir is a named error");
    return kbtest::finish();
}
