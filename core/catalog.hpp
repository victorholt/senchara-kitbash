// catalog.hpp -- the kit content under one or more data dirs: `<dir>/kits`, `<dir>/kit_pieces`, `<dir>/kit_materials`,
// `<dir>/styles` (style packs, core/styles.hpp), `<dir>/plans` (town and room plans, core/plans.hpp), one JSON def
// per `*.json` file. Later dirs override earlier ones by id (a mod over core); within a dir files load in name order, so the later name wins on every machine. Each def is tagged `_source_mod` = its dir's folder name.
// JSON rules (senchara's ContentJson): a `null` object value deletes the key; a `null` inside an array refuses the file
// (it would shift the later elements). A refused or unreadable file is a warning, not a failure.
#pragma once
#include "core/result.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <string>
#include <vector>

namespace kitbash {

struct CatalogEntry {
    std::string id;
    std::string file;   // the file it came from
    nlohmann::json def;
};

struct Catalog {
    std::map<std::string, CatalogEntry> kits, pieces, materials, styles, plans;
    std::vector<std::string> warnings;

    /// Fails only when a data dir does not exist.
    static Result<Catalog> load(const std::vector<std::string> &data_dirs);

private:
    static Result<Catalog> load_or_throw(const std::vector<std::string> &data_dirs);
};

/// Text -> JSON with the null rules above, or the reason it is refused.
Result<nlohmann::json> decode_json(const std::string &text);

} // namespace kitbash
