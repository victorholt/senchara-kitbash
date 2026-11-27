#include "core/styles.hpp"

namespace kitbash {
namespace {
using nlohmann::json;

// calls fn(part, where) for every part of the kit's own `parts` and each variant's `add`; stops at fn's first error
template <class J, class F> std::string each_part(J &kit, F fn) {
    auto walk = [&](J &list, const std::string &where) -> std::string {
        if (!list.is_array()) return "";
        for (size_t i = 0; i < list.size(); ++i) {
            if (auto e = fn(list[i], where + "[" + std::to_string(i) + "]"); !e.empty()) return e;
        }
        return "";
    };
    if (kit.contains("parts")) {
        if (auto e = walk(kit["parts"], "parts"); !e.empty()) return e;
    }
    if (kit.contains("variants") && kit["variants"].is_object()) {
        for (auto it = kit["variants"].begin(); it != kit["variants"].end(); ++it) {
            if (it->is_object() && it->contains("add")) {
                if (auto e = walk((*it)["add"], "variants." + it.key() + ".add"); !e.empty()) return e;
            }
        }
    }
    return "";
}

bool is_abstract(const json &p) { return p.is_object() && p.contains("part"); }

std::string part_label(const json &p, const std::string &where) {
    return p.contains("id") && p["id"].is_string() ? "part " + p["id"].get<std::string>() : where;
}
} // namespace

bool needs_style(const json &kit) {
    if (!kit.is_object()) return false;
    bool any = false;
    each_part(kit, [&](const json &p, const std::string &) { any |= is_abstract(p); return std::string(); });
    if (kit.contains("outputs") && kit["outputs"].is_object()) {
        for (const auto &o : kit["outputs"]) any |= o.is_string() && o.get<std::string>().find("{style}") != std::string::npos;
    }
    return any;
}

Result<json> apply_style(const json &kit, const std::string &kit_id, const CatalogEntry *style) {
    using R = Result<json>;
    const std::string k = "kit " + kit_id + ": ";
    if (!kit.is_object()) return R::fail(k + "not an object");
    if (!style) {
        std::string first;
        each_part(kit, [&](const json &p, const std::string &where) {
            if (first.empty() && is_abstract(p)) first = part_label(p, where);
            return std::string();
        });
        if (first.empty() && needs_style(kit)) return R::fail(k + "an output path uses {style} but no style was given");
        if (!first.empty()) return R::fail(k + first + " is an abstract part and needs a style; none was given");
        return R::ok(kit);
    }
    const json &pack = style->def;
    const std::string s = "style " + style->id;
    if (!pack.contains("format") || pack["format"] != "style" || !pack.contains("version") || pack["version"] != 1)
        return R::fail(s + ": format must be \"style\", version 1");
    if (!pack.contains("parts") || !pack["parts"].is_object()) return R::fail(s + ": parts must be an object");

    json out = kit;
    const std::string err = each_part(out, [&](json &p, const std::string &where) -> std::string {
        if (!is_abstract(p)) return "";
        const std::string label = part_label(p, where);
        if (!p["part"].is_string() || p["part"].get<std::string>().empty())
            return k + label + ": part must be a non-empty name";
        for (const char *f : {"primitive", "generator", "piece"}) {
            if (p.contains(f)) return k + label + ": an abstract part (part) cannot also name a " + f;
        }
        const std::string name = p["part"];
        if (!pack["parts"].contains(name))
            return k + label + " asks for part '" + name + "', which " + s + " does not define";
        const json &def = pack["parts"][name];
        if (!def.is_object()) return s + ": parts." + name + " must be an object";
        json merged = def;
        for (auto it = p.begin(); it != p.end(); ++it) {
            if (it.key() == "part") continue;
            if (it.key() == "params" && it->is_object() && merged.contains("params") && merged["params"].is_object()) {
                for (auto q = it->begin(); q != it->end(); ++q) merged["params"][q.key()] = *q;
            } else {
                merged[it.key()] = *it;
            }
        }
        p = std::move(merged);
        return "";
    });
    if (!err.empty()) return R::fail(err);

    if (out.contains("outputs") && out["outputs"].is_object()) {
        const std::string name = style->id.substr(style->id.find(':') + 1);
        for (auto &o : out["outputs"]) {
            if (!o.is_string()) continue;
            std::string path = o;
            for (size_t at; (at = path.find("{style}")) != std::string::npos;) path.replace(at, 7, name);
            o = path;
        }
    }
    return R::ok(std::move(out));
}

} // namespace kitbash
