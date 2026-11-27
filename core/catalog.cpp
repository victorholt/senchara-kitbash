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

// UTF-8 on every platform (path::string() throws on Windows for a name outside the code page)
static std::string utf8(const fs::path &p) { return p.u8string(); }

Result<Catalog> Catalog::load(const std::vector<std::string> &data_dirs) {
    try {
        return load_or_throw(data_dirs);
    } catch (const std::exception &e) {   // filesystem_error, a bad conversion: the API never throws
        return Result<Catalog>::fail(std::string("loading the catalog: ") + e.what());
    }
}

Result<Catalog> Catalog::load_or_throw(const std::vector<std::string> &data_dirs) {
    Catalog c;
    const std::pair<const char *, std::map<std::string, CatalogEntry> *> kinds[] = {
        {"kits", &c.kits}, {"kit_pieces", &c.pieces}, {"kit_materials", &c.materials}, {"styles", &c.styles}, {"plans", &c.plans}};
    for (const auto &dir : data_dirs) {
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) return Result<Catalog>::fail("no data dir " + dir);
        fs::path norm = fs::path(dir).lexically_normal();
        if (norm.filename().empty()) norm = norm.parent_path();   // "data/core/"
        const std::string mod = utf8(norm.filename());
        for (const auto &[sub, store] : kinds) {
            const fs::path kdir = fs::path(dir) / sub;
            if (!fs::is_directory(kdir, ec)) continue;
            std::vector<fs::path> files;
            for (fs::directory_iterator it(kdir, ec), end; !ec && it != end; it.increment(ec)) {
                std::error_code fec;
                if (it->is_regular_file(fec) && it->path().extension() == ".json") files.push_back(it->path());
            }
            if (ec) c.warnings.push_back(utf8(kdir) + ": " + ec.message() + ", listing stopped");
            std::sort(files.begin(), files.end());
            for (const auto &f : files) {
                std::ifstream in(f, std::ios::binary);
                std::stringstream ss;
                ss << in.rdbuf();
                auto j = decode_json(ss.str());
                if (!j) { c.warnings.push_back(utf8(f) + ": " + j.error() + ", skipped"); continue; }
                auto &def = j.value();
                if (!def.is_object() || !def.contains("id") || !def["id"].is_string()) {
                    c.warnings.push_back(utf8(f) + ": no string id, skipped");
                    continue;
                }
                const std::string id = def["id"];
                def["_source_mod"] = mod;   // always the dir it came from, like senchara's
                if (store->count(id)) c.warnings.push_back(utf8(f) + ": overrides " + id + " from " + (*store)[id].file);
                (*store)[id] = CatalogEntry{id, utf8(f), std::move(def)};
            }
        }
    }
    return Result<Catalog>::ok(std::move(c));
}

} // namespace kitbash
