// glb_tests.cpp -- the GLB writer, read back with a minimal GLB reader: no images, one primitive per kit material
// (tagged extras.kit_material), named nodes for `node` parts at their pivots, buffers that add up.
#include "core/glb_writer.hpp"
#include "tests/test_main.hpp"

#include <cstring>
#include <set>

using namespace kitbash;
using nlohmann::json;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";

struct Glb { bool ok = false; json doc; std::vector<uint8_t> bin; std::string why; };

uint32_t u32(const std::vector<uint8_t> &b, size_t at) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) v |= uint32_t(b[at + i]) << (8 * i);
    return v;
}

Glb read_glb(const std::vector<uint8_t> &b) {
    Glb g;
    if (b.size() < 20 || u32(b, 0) != 0x46546C67 || u32(b, 4) != 2) { g.why = "not a GLB 2"; return g; }
    if (u32(b, 8) != b.size()) { g.why = "header length is not the file length"; return g; }
    const uint32_t jlen = u32(b, 12);
    if (u32(b, 16) != 0x4E4F534A || 20 + jlen > b.size()) { g.why = "no JSON chunk"; return g; }
    g.doc = json::parse(b.begin() + 20, b.begin() + 20 + jlen, nullptr, false);
    if (g.doc.is_discarded()) { g.why = "JSON chunk does not parse"; return g; }
    const size_t at = 20 + jlen;
    if (at + 8 > b.size() || u32(b, at + 4) != 0x004E4942) { g.why = "no BIN chunk"; return g; }
    const uint32_t blen = u32(b, at);
    if (at + 8 + blen != b.size()) { g.why = "BIN chunk length"; return g; }
    g.bin.assign(b.begin() + at + 8, b.end());
    g.ok = true;
    return g;
}

const MeshData *variant(const std::vector<MeshData> &outs, const std::string &name) {
    for (const auto &m : outs) if (m.variant == name) return &m;
    return nullptr;
}
} // namespace

int main() {
    auto b = Builder::open({CORE});
    CHECK(b, "core loads: " + b.error());
    if (!b) return kbtest::finish();
    auto wall = b->build("core:wood_wall");
    CHECK(wall, "core:wood_wall builds: " + wall.error());
    if (!wall) return kbtest::finish();

    const MeshData *door = variant(wall.value(), "door");
    CHECK(door != nullptr, "core:wood_wall has a door output");
    if (!door) return kbtest::finish();
    CHECK(!door->nodes.empty() && door->nodes[0].name == "door_leaf", "the door output has its door_leaf node");

    auto bytes = write_glb(*door, &b->catalog());
    CHECK(bytes, "the door writes: " + bytes.error());
    if (!bytes) return kbtest::finish();
    Glb g = read_glb(bytes.value());
    CHECK(g.ok, "the GLB reads back: " + g.why);
    if (!g.ok) return kbtest::finish();
    const json &d = g.doc;

    for (const char *k : {"images", "textures", "samplers"}) CHECK(!d.contains(k), std::string("no ") + k);
    for (const auto &m : d["materials"]) {
        CHECK(m["pbrMetallicRoughness"].count("baseColorTexture") == 0, "no texture reference");
        CHECK(m["extras"]["kit_material"] == m["name"], "material " + m["name"].get<std::string>() + " carries its id");
    }
    CHECK(d["buffers"][0]["byteLength"] == g.bin.size(), "the buffer is the BIN chunk");

    // nodes: kit_root > kit + door_leaf, the leaf at its pivot
    std::set<std::string> names;
    for (const auto &n : d["nodes"]) names.insert(n["name"].get<std::string>());
    CHECK(names.count("kit_root") && names.count("kit") && names.count("door_leaf"), "kit_root, kit and door_leaf nodes");
    for (const auto &n : d["nodes"]) {
        if (n["name"] == "door_leaf") {
            CHECK(n.contains("translation") && std::abs(n["translation"][0].get<float>() - door->nodes[0].pivot[0]) < 1e-5,
                  "door_leaf sits at its pivot");
        }
    }

    // one primitive per kit material in each mesh, each tagged; the counts match the build
    size_t prims = 0, tris = 0;
    std::set<std::string> leaf_mats;
    for (const auto &m : d["meshes"]) {
        std::set<std::string> seen;
        for (const auto &p : m["primitives"]) {
            const std::string id = p["extras"]["kit_material"];
            CHECK(seen.insert(id).second, m["name"].get<std::string>() + ": one primitive for " + id);
            CHECK(d["materials"][p["material"].get<int>()]["extras"]["kit_material"] == id, "primitive's material is " + id);
            const auto &acc = d["accessors"][p["indices"].get<int>()];
            tris += acc["count"].get<size_t>() / 3;
            const auto &pos = d["accessors"][p["attributes"]["POSITION"].get<int>()];
            CHECK(pos.contains("min") && pos.contains("max"), "POSITION has bounds");
            if (m["name"] == "door_leaf") leaf_mats.insert(id);
            ++prims;
        }
    }
    CHECK(prims == door->surfaces.size(), "one primitive per surface");
    CHECK(int(tris) == door->triangles, "the GLB holds every triangle");
    CHECK(!leaf_mats.empty(), "the door_leaf mesh has primitives of its own");

    // winding: the first triangle's face normal agrees with its stored vertex normals (counter-clockwise, outward)
    const auto &p0 = d["meshes"][0]["primitives"][0];
    auto fetch = [&](int accessor, uint32_t i, int comps, float *out) {
        const auto &acc = d["accessors"][accessor];
        const auto &view = d["bufferViews"][acc["bufferView"].get<int>()];
        std::memcpy(out, g.bin.data() + view["byteOffset"].get<size_t>() + i * comps * 4, comps * 4);
    };
    uint32_t tri[3];
    for (int k = 0; k < 3; ++k) fetch(p0["indices"], k, 1, reinterpret_cast<float *>(&tri[k]));
    float a[3], bb[3], c[3], n[3];
    fetch(p0["attributes"]["POSITION"], tri[0], 3, a);
    fetch(p0["attributes"]["POSITION"], tri[1], 3, bb);
    fetch(p0["attributes"]["POSITION"], tri[2], 3, c);
    fetch(p0["attributes"]["NORMAL"], tri[0], 3, n);
    const float u[3] = {bb[0] - a[0], bb[1] - a[1], bb[2] - a[2]}, v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const float fn[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    CHECK(fn[0] * n[0] + fn[1] * n[1] + fn[2] * n[2] > 0, "triangles are counter-clockwise seen from outside");

    MeshData empty;
    CHECK(!write_glb(empty), "an output with no surfaces is an error, not an empty GLB");

    // a surface with no triangles is skipped (glTF forbids an accessor of count 0)
    MeshData mixed = *door;
    mixed.surfaces.push_back(Surface{"core:empty", "", {}, {}, {}, {}});
    auto mb = write_glb(mixed, &b->catalog());
    CHECK(mb, "an output with one empty surface still writes: " + mb.error());
    if (mb) {
        bool found = false;
        for (const auto &m : read_glb(mb.value()).doc["materials"]) found |= m["name"] == "core:empty";
        CHECK(!found, "the empty surface writes no primitive and no material");
    }
    MeshData only_empty;
    only_empty.surfaces.push_back(Surface{"core:empty", "", {}, {}, {}, {}});
    CHECK(!write_glb(only_empty), "an output whose surfaces are all empty is an error");

    // a material name that is not UTF-8 is an error returned, never an exception thrown
    MeshData bad;
    bad.kit_id = "test:bad";
    bad.surfaces.push_back(Surface{"bad\xff\xfename", "", {0, 0, 0, 1, 0, 0, 0, 1, 0}, {0, 0, 1, 0, 0, 1, 0, 0, 1},
                                   {0, 0, 1, 0, 0, 1}, {0, 1, 2}});
    bool threw = false;
    Result<std::vector<uint8_t>> rb = Result<std::vector<uint8_t>>::fail("not run");
    try { rb = write_glb(bad); } catch (...) { threw = true; }
    CHECK(!threw, "write_glb does not throw on an invalid UTF-8 material name");
    CHECK(!threw && !rb && rb.error().find("test:bad") != std::string::npos,
          "it returns an error naming the kit: " + rb.error());
    return kbtest::finish();
}
