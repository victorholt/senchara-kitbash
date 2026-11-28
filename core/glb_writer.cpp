#include "core/glb_writer.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>

namespace kitbash {
namespace {
using nlohmann::json;

// "#rrggbb" (sRGB) -> linear RGBA; anything else -> white
std::vector<double> base_color(const std::string &hex) {
    std::vector<double> c = {1, 1, 1, 1};
    if (hex.size() < 7 || hex[0] != '#') return c;
    for (int i = 0; i < 3; ++i) {
        const double s = std::strtol(hex.substr(1 + i * 2, 2).c_str(), nullptr, 16) / 255.0;
        c[i] = s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
    }
    return c;
}

struct Bin {
    std::vector<uint8_t> bytes;
    json views = json::array(), accessors = json::array();

    // append `data` as its own 4-byte-aligned buffer view; -> the accessor index
    template <class T>
    int add(const std::vector<T> &data, int components, int component_type, const char *type, int target) {
        while (bytes.size() % 4) bytes.push_back(0);
        const size_t off = bytes.size(), len = data.size() * sizeof(T);
        bytes.resize(off + len);
        std::memcpy(bytes.data() + off, data.data(), len);
        views.push_back({{"buffer", 0}, {"byteOffset", off}, {"byteLength", len}, {"target", target}});
        json acc = {{"bufferView", views.size() - 1}, {"componentType", component_type},
                    {"count", data.size() / size_t(components)}, {"type", type}};
        accessors.push_back(acc);
        return int(accessors.size() - 1);
    }
};
constexpr int FLOAT = 5126, UINT32 = 5125, ARRAY_BUFFER = 34962, ELEMENT_ARRAY_BUFFER = 34963;
} // namespace

Result<std::vector<uint8_t>> write_glb(const MeshData &mesh, const Catalog *catalog) {
    using R = Result<std::vector<uint8_t>>;
    std::map<std::string, std::vector<const Surface *>> by_node;   // "" (the main mesh) sorts first
    for (const auto &s : mesh.surfaces) {
        if (!s.indices.empty()) by_node[s.node].push_back(&s);   // glTF forbids an empty accessor (count 0)
    }
    if (by_node.empty()) return R::fail("kit " + mesh.kit_id + " output " + mesh.variant + ": no surfaces");

    Bin bin;
    json materials = json::array(), meshes = json::array(), nodes = json::array();
    std::map<std::string, int> mat_index;
    nodes.push_back({{"name", "kit_root"}, {"children", json::array()}});
    for (const auto &[node_name, surfaces] : by_node) {
        float pivot[3] = {0, 0, 0};
        for (const auto &n : mesh.nodes) {
            if (n.name == node_name) std::copy(n.pivot, n.pivot + 3, pivot);
        }
        json prims = json::array();
        for (const Surface *s : surfaces) {
            if (!mat_index.count(s->material)) {
                double roughness = 0.85;
                std::string tint = "#ffffff";
                if (catalog && catalog->materials.count(s->material)) {
                    const json &def = catalog->materials.at(s->material).def;
                    if (def.contains("roughness") && def["roughness"].is_number()) roughness = def["roughness"];
                    if (def.contains("tint") && def["tint"].is_string()) tint = def["tint"];
                }
                mat_index[s->material] = int(materials.size());
                materials.push_back({{"name", s->material},
                                     {"pbrMetallicRoughness",
                                      {{"baseColorFactor", base_color(tint)}, {"metallicFactor", 0.0},
                                       {"roughnessFactor", roughness}}},
                                     {"extras", {{"kit_material", s->material}}}});
            }
            std::vector<float> P = s->positions;
            float lo[3] = {INFINITY, INFINITY, INFINITY}, hi[3] = {-INFINITY, -INFINITY, -INFINITY};
            for (size_t i = 0; i < P.size(); ++i) {
                P[i] -= pivot[i % 3];
                lo[i % 3] = std::min(lo[i % 3], P[i]);
                hi[i % 3] = std::max(hi[i % 3], P[i]);
            }
            const int pos = bin.add(P, 3, FLOAT, "VEC3", ARRAY_BUFFER);
            bin.accessors[pos]["min"] = {lo[0], lo[1], lo[2]};   // glTF requires POSITION bounds
            bin.accessors[pos]["max"] = {hi[0], hi[1], hi[2]};
            const int nrm = bin.add(s->normals, 3, FLOAT, "VEC3", ARRAY_BUFFER);
            const int uv = bin.add(s->uvs, 2, FLOAT, "VEC2", ARRAY_BUFFER);
            const int idx = bin.add(s->indices, 1, UINT32, "SCALAR", ELEMENT_ARRAY_BUFFER);
            json attrs = {{"POSITION", pos}, {"NORMAL", nrm}, {"TEXCOORD_0", uv}};
            const size_t nv = s->positions.size() / 3;
            if (s->ao.size() == nv && s->sky.size() == nv) {   // baked shading: COLOR_0 = (ao, ao, ao, sky)
                std::vector<float> c(nv * 4);
                for (size_t v = 0; v < nv; ++v) c[v * 4] = c[v * 4 + 1] = c[v * 4 + 2] = s->ao[v], c[v * 4 + 3] = s->sky[v];
                attrs["COLOR_0"] = bin.add(c, 4, FLOAT, "VEC4", ARRAY_BUFFER);
            }
            prims.push_back({{"attributes", attrs},
                             {"indices", idx},
                             {"material", mat_index[s->material]},
                             {"mode", 4},
                             {"extras", {{"kit_material", s->material}}}});
        }
        const std::string name = node_name.empty() ? "kit" : node_name;
        meshes.push_back({{"name", name}, {"primitives", prims}});
        json node = {{"name", name}, {"mesh", meshes.size() - 1}};
        if (pivot[0] != 0 || pivot[1] != 0 || pivot[2] != 0) node["translation"] = {pivot[0], pivot[1], pivot[2]};
        nodes[0]["children"].push_back(nodes.size());
        nodes.push_back(node);
    }
    while (bin.bytes.size() % 4) bin.bytes.push_back(0);

    json doc = {{"asset", {{"version", "2.0"}, {"generator", "senchara-kitbash"}}},
                {"scene", 0},
                {"scenes", json::array({{{"nodes", {0}}}})},
                {"nodes", nodes},
                {"meshes", meshes},
                {"materials", materials},
                {"accessors", bin.accessors},
                {"bufferViews", bin.views},
                {"buffers", json::array({{{"byteLength", bin.bytes.size()}}})}};
    std::string text;
    try {
        text = doc.dump();
    } catch (const json::exception &e) {   // a name that is not valid UTF-8
        return R::fail("kit " + mesh.kit_id + " output " + mesh.variant + ": " + e.what());
    }
    while (text.size() % 4) text.push_back(' ');

    std::vector<uint8_t> out;
    auto u32 = [&out](uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); };
    u32(0x46546C67);   // "glTF"
    u32(2);
    u32(uint32_t(12 + 8 + text.size() + 8 + bin.bytes.size()));
    u32(uint32_t(text.size()));
    u32(0x4E4F534A);   // "JSON"
    out.insert(out.end(), text.begin(), text.end());
    u32(uint32_t(bin.bytes.size()));
    u32(0x004E4942);   // "BIN\0"
    out.insert(out.end(), bin.bytes.begin(), bin.bytes.end());
    return R::ok(std::move(out));
}

Result<bool> write_glb_file(const MeshData &mesh, const std::string &path, const Catalog *catalog) {
    auto bytes = write_glb(mesh, catalog);
    if (!bytes) return Result<bool>::fail(bytes.error());
    std::error_code ec;
    const auto dir = std::filesystem::path(path).parent_path();
    if (!dir.empty()) std::filesystem::create_directories(dir, ec);
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char *>(bytes->data()), std::streamsize(bytes->size()));
    if (!f) return Result<bool>::fail("cannot write " + path);
    return Result<bool>::ok(true);
}

} // namespace kitbash
