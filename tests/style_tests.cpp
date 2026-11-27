// style_tests.cpp -- style packs: one recipe (styled:hut) x two packs -> meshes whose materials differ exactly as the
// packs say; the merge rule; {style} in output paths; and each named error.
#include "core/mesh.hpp"
#include "core/styles.hpp"
#include "tests/test_main.hpp"

#include <filesystem>
#include <fstream>
#include <set>

using namespace kitbash;
namespace fs = std::filesystem;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";
const std::string STYLED = std::string(KITBASH_DATA_DIR) + "/../tests/data/styled";

std::set<std::string> materials(const MeshData &m) {
    std::set<std::string> out;
    for (const auto &s : m.surfaces) out.insert(s.material);
    return out;
}
const MeshData *variant(const std::vector<MeshData> &outs, const std::string &name) {
    for (const auto &m : outs) if (m.variant == name) return &m;
    return nullptr;
}
} // namespace

int main() {
    auto b = Builder::open({CORE, STYLED});
    CHECK(b, "core + the styled fixture load: " + b.error());
    if (!b) return kbtest::finish();
    CHECK(b->catalog().styles.count("core:plain_timber") && b->catalog().styles.count("core:plain_stone"),
          "the catalog loads styles/");
    CHECK(b->needs_style("styled:hut") && !b->needs_style("core:wood_wall"), "needs_style: abstract kit yes, plain no");

    auto timber = b->build("styled:hut", "core:plain_timber");
    auto stone = b->build("styled:hut", "core:plain_stone");
    CHECK(timber, "builds with core:plain_timber: " + timber.error());
    CHECK(stone, "builds with core:plain_stone: " + stone.error());
    if (timber && stone) {
        const MeshData *tb = variant(timber.value(), "base"), *sb = variant(stone.value(), "base");
        CHECK(tb && sb, "both have a base output");
        if (tb && sb) {
            // the door's material is the kit's own (red_paint) and the step is concrete: only the packs' parts differ
            CHECK(materials(*tb) == std::set<std::string>({"core:oak_plank", "core:roof_tile", "core:red_paint",
                                                           "core:field_stone"}), "timber: the pack's wall and roof");
            CHECK(materials(*sb) == std::set<std::string>({"core:grey_stone", "core:roof_slate", "core:red_paint",
                                                           "core:field_stone"}), "stone: the pack's wall and roof");
            CHECK(tb->output_path == "assets/kit/styled/hut_plain_timber.glb" &&
                      sb->output_path == "assets/kit/styled/hut_plain_stone.glb",
                  "{style} is the style id's name: " + tb->output_path + ", " + sb->output_path);
            CHECK(tb->style == "core:plain_timber" && sb->style == "core:plain_stone", "MeshData carries its style");
        }
        const MeshData *open = variant(stone.value(), "open");
        CHECK(open && !materials(*open).count("core:red_paint"), "a variant removes an abstract part by id");
    }
    auto again = b->build("styled:hut", "core:plain_timber");
    CHECK(again && timber && again->front().triangles == timber->front().triangles,
          "the original def is restored between styled builds");
    auto plain = b->build("core:wood_wall", "core:plain_stone");
    CHECK(plain && !plain->empty() && plain->front().style.empty(), "a kit with no abstract part ignores the style");

    // the merge rule, on the resolved def
    const auto &pack = b->catalog().styles.at("core:plain_stone");
    auto def = apply_style(b->catalog().kits.at("styled:hut").def, "styled:hut", &pack);
    CHECK(def, "apply_style resolves: " + def.error());
    if (def) {
        const auto &front = def.value()["parts"][1];
        CHECK(front["params"]["size"] == nlohmann::json::array({2, 2.4, 0.1}), "a kit param replaces the pack's");
        CHECK(front["params"]["bevel"] == 0.03, "a param only the pack gives stays");
        CHECK(front["primitive"] == "core:box" && front["material"] == "core:grey_stone" && !front.contains("part"),
              "the pack supplies primitive and material; part is dropped");
        CHECK(front["id"] == "front" && front["at"] == nlohmann::json::array({1, 0, 1.9}), "id and at are the kit's");
        CHECK(def.value()["parts"][3]["material"] == "core:red_paint", "a kit material overrides the pack's");
    }

    // errors
    auto nostyle = b->build("styled:hut");
    CHECK(!nostyle && nostyle.error().find("kit styled:hut: part back is an abstract part and needs a style") !=
                          std::string::npos, "no style is a named error: " + nostyle.error());
    auto unknown = b->build("styled:hut", "core:no_such_style");
    CHECK(!unknown && unknown.error() == "unknown style core:no_such_style", "an unknown style is named: " + unknown.error());

    const fs::path mod = fs::temp_directory_path() / "kitbash_style_tests" / "partial";
    fs::remove_all(mod.parent_path());
    fs::create_directories(mod / "styles");
    std::ofstream(mod / "styles" / "walls_only.json")
        << R"({"format":"style","version":1,"id":"partial:walls_only","parts":{"wall":{"primitive":"core:box",)"
           R"("params":{"size":[1,1,1]},"material":"core:oak_plank"}}})";
    std::ofstream(mod / "styles" / "bad.json") << R"({"format":"kit","version":1,"id":"partial:bad","parts":{}})";
    auto pb = Builder::open({CORE, STYLED, mod.string()});
    CHECK(pb, "a mod with style packs loads: " + pb.error());
    if (pb) {
        auto lacks = pb->build("styled:hut", "partial:walls_only");
        CHECK(!lacks && lacks.error() ==
                            "kit styled:hut: part roof asks for part 'roof', which style partial:walls_only does not define",
              "a part the pack does not define names kit, part and pack: " + lacks.error());
        auto bad = pb->build("styled:hut", "partial:bad");
        CHECK(!bad && bad.error().find("style partial:bad: format must be") != std::string::npos,
              "a pack with the wrong format is named: " + bad.error());
    }
    fs::remove_all(mod.parent_path());
    return kbtest::finish();
}
