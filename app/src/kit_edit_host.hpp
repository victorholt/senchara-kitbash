// kit_edit_host.hpp -- the app's editing half (docs/app.md "Editing"): a Lua state with the library's own KitEdit ops
// (lua/kit_edit.lua, kit_edit_instance.lua -- the ops senchara's Duskwind editor and its `kit.edit` MCP command run),
// KitBash.validate, the part schemas and part bounds; and KitDoc, one open kit file with undo / redo and a canonical
// save. Pure C++ over core/ (no Godot): JSON in, JSON out, through a small Lua table `KitApp` (kit_edit_host.cpp).
#pragma once
#include "core/catalog.hpp"
#include "core/lua_host.hpp"
#include "core/result.hpp"

#include <nlohmann/json.hpp>

#include <memory>
#include <string>
#include <vector>

namespace kitbash_app {
using json = nlohmann::json;

/// The library's canonical kit text: keys sorted, 2-space indent, one value per line, a final newline (every
/// data/core kit is byte-identical to it). Integers and floats stay apart (`2` vs `2.0`).
std::string canonical(const json &doc);

class KitEditHost {
public:
    /// A Lua state over `catalog` with KitEdit installed. Fails with the Lua error.
    static kitbash::Result<std::unique_ptr<KitEditHost>> open(const kitbash::Catalog &catalog);

    /// { ok, errors: [{path, message}], kit?, added? }: the ops (senchara's `kit.edit` names and named args) applied
    /// in order to `kit`, then KitBash.validate. A refused op changes nothing; its error is `ops[i] <op>: ...`.
    json apply(const json &kit, const json &ops);
    /// [{path, message}] from KitBash.validate (empty = valid).
    json validate(const json &kit);
    /// { <param>: {type, default?, min?, max?, values?, doc?} } for one part's primitive / generator / piece.
    json part_schema(const json &part);
    /// { <param>: field } of a kit instance's template ({} when it is not an instance).
    json template_schema(const json &kit);
    /// { <part id>: {min: [x,y,z], max: [x,y,z]} } in kit space for `variant` ("" = base), or {} when it does not mesh.
    json part_bounds(const json &kit, const std::string &variant);
    /// The palette: primitives / generators with schemas, pieces, materials, edit ops (senchara's `kit.describe`).
    json describe();

private:
    KitEditHost() = default;
    json call(const char *fn, const json &arg);   // KitApp[fn](arg) -> its one result, or {ok=false, errors}
    std::unique_ptr<kitbash::LuaHost> host_;
};

/// One kit file open for editing: the document, its saved text, undo / redo.
struct KitDoc {
    std::string id, file;
    json doc;
    std::string saved;               // the file's text as read / last written
    std::string saved_doc;           // canonical() of that text's document
    std::vector<json> undo, redo;
    std::string selected;            // a part id, "" = the kit

    bool dirty() const { return canonical(doc) != saved_doc; }
    bool hand_formatted() const { return saved != saved_doc; }   // Save rewrites it canonical
    /// Reads `file`. Error: unreadable or not JSON.
    static kitbash::Result<KitDoc> load(const std::string &id, const std::string &file);
    void commit(json next);          // push undo, clear redo
    /// Writes canonical(doc) to `file` (or `out` when given). Error: cannot write.
    kitbash::Result<bool> save(const std::string &out = "");
};

} // namespace kitbash_app
