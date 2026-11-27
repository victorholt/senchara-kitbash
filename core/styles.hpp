// styles.hpp -- style packs (docs/style-packs.md). A kit part may say `"part": "<name>"` (wall, roof, door, ...: an
// open vocabulary) instead of naming a primitive, generator or piece; a style pack (`<data dir>/styles/*.json`,
// `{ "format": "style", "version": 1, "id", "parts": { "<name>": { concrete part fields } } }`) supplies each name.
// Merge rule, per abstract part: start from the pack's entry; every top-level field the kit's part gives replaces the
// pack's (id, at, rot, node, material, ...), except `params`, which merges one key deep (the kit's key wins, a key
// only the pack gives stays); `part` itself is dropped. `{style}` in an output path is the style id after its colon.
#pragma once
#include "core/catalog.hpp"
#include "core/result.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace kitbash {

/// True when the kit has an abstract part (in `parts` or a variant's `add`) or an output path with `{style}`.
bool needs_style(const nlohmann::json &kit);

/// The kit with every abstract part made concrete from `style` and `{style}` filled in. `style` = nullptr: the kit
/// needs none, or the error names its first abstract part. Errors name the kit, the part and the pack.
Result<nlohmann::json> apply_style(const nlohmann::json &kit, const std::string &kit_id, const CatalogEntry *style);

} // namespace kitbash
