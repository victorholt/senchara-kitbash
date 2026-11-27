// catalog_tests.cpp -- later data dirs override earlier ones by id; senchara's JSON null rules; bad files warn.
#include "core/catalog.hpp"
#include "tests/test_main.hpp"

#include <filesystem>
#include <fstream>

using namespace kitbash;
namespace fs = std::filesystem;

int main() {
    const std::string core = std::string(KITBASH_DATA_DIR) + "/core";
    const fs::path mod = fs::temp_directory_path() / "kitbash_catalog_tests" / "mymod";
    fs::remove_all(mod.parent_path());
    fs::create_directories(mod / "kit_materials");
    std::ofstream(mod / "kit_materials" / "plaster.json")
        << R"({"format":"kit_material","version":1,"id":"core:plaster","image":"a.png","roughness":0.5,"tint":null})";
    std::ofstream(mod / "kit_materials" / "bad.json") << R"({"id":"mymod:bad","list":[1,null,2]})";
    std::ofstream(mod / "kit_materials" / "broken.json") << "{ not json";

    auto c = Catalog::load({core, mod.string()});
    CHECK(c, "loads: " + c.error());
    if (!c) return kbtest::finish();
    CHECK(c->kits.size() > 0 && c->pieces.size() > 0, "core's kits and pieces load");
    const auto &p = c->materials.at("core:plaster");
    CHECK(p.def["roughness"] == 0.5 && p.def["_source_mod"] == "mymod", "the later dir's core:plaster wins, tagged mymod");
    CHECK(!p.def.contains("tint"), "a null object value deletes the key");
    CHECK(!c->materials.count("mymod:bad"), "a null inside an array refuses the file");
    int refused = 0;
    for (const auto &w : c->warnings) refused += w.find("skipped") != std::string::npos;
    CHECK(refused == 2, "both refused files warn");
    CHECK(c->kits.at("core:wood_wall").def["_source_mod"] == "core", "core's defs are tagged core");
    CHECK(!Catalog::load({core + "/missing"}), "a missing data dir fails");
    fs::remove_all(mod.parent_path());
    return kbtest::finish();
}
