#include "core/catalog.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;

namespace kitbash {
namespace {
// false when an array holds a null
bool strip_nulls(nlohmann::json &j) {
    if (j.is_object()) {
        for (auto it = j.begin(); it != j.end();) {
            if (it->is_null()) { it = j.erase(it); continue; }
            if (!strip_nulls(*it)) return false;
            ++it;
        }
    } else if (j.is_array()) {
        for (auto &x : j) {
            if (x.is_null() || !strip_nulls(x)) return false;
        }
    }
    return true;
}
} // namespace

Result<nlohmann::json> decode_json(const std::string &text) {
    auto j = nlohmann::json::parse(text, nullptr, false);
    if (j.is_discarded()) return Result<nlohmann::json>::fail("not JSON");
    if (!strip_nulls(j)) return Result<nlohmann::json>::fail("a null inside an array");
    return Result<nlohmann::json>::ok(std::move(j));
}

Result<Catalog> Catalog::load(const std::vector<std::string> &data_dirs) {
    Catalog c;
    const std::pair<const char *, std::map<std::string, CatalogEntry> *> kinds[] = {
        {"kits", &c.kits}, {"kit_pieces", &c.pieces}, {"kit_materials", &c.materials}};
    for (const auto &dir : data_dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) return Result<Catalog>::fail("no data dir " + dir);
        fs::path norm = fs::path(dir).lexically_normal();
        if (norm.filename().empty()) norm = norm.parent_path();   // "data/core/"
        const std::string mod = norm.filename().string();
        for (const auto &[sub, store] : kinds) {
            const fs::path kdir = fs::path(dir) / sub;
            if (!fs::is_directory(kdir, ec)) continue;
            std::vector<fs::path> files;
            for (const auto &e : fs::directory_iterator(kdir, ec)) {
                if (e.is_regular_file() && e.path().extension() == ".json") files.push_back(e.path());
            }
            std::sort(files.begin(), files.end());
            for (const auto &f : files) {
                std::ifstream in(f, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                auto j = decode_json(ss.str());
                if (!j) { c.warnings.push_back(f.string() + ": " + j.error() + ", skipped"); continue; }
                auto &def = j.value();
                if (!def.is_object() || !def.contains("id") || !def["id"].is_string()) {
                    c.warnings.push_back(f.string() + ": no string id, skipped");
                    continue;
                }
                const std::string id = def["id"];
                def["_source_mod"] = mod;   // always the dir it came from, like senchara's
                if (store->count(id)) c.warnings.push_back(f.string() + ": overrides " + id + " from " + (*store)[id].file);
                (*store)[id] = CatalogEntry{id, f.string(), std::move(def)};
            }
        }
    }
    return Result<Catalog>::ok(std::move(c));
}

} // namespace kitbash
