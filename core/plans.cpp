#include "core/plans.hpp"

#include <algorithm>
#include <tuple>

namespace kitbash {
namespace {
using nlohmann::json;

// Reads fields of a plan def; the first problem is kept in `err` as "plan <id>: <path>: <what>".
struct Reader {
    const Catalog &catalog;
    std::string id, err;
    double w = 0, d = 0;

    bool fail(const std::string &path, const std::string &what) {
        if (err.empty()) err = "plan " + id + ": " + path + ": " + what;
        return false;
    }
    static std::string at(const std::string &path, const char *k) { return path.empty() ? k : path + "." + k; }
    bool num(const json &o, const char *k, const std::string &path, double &out) {
        if (!o.contains(k) || !o[k].is_number()) return fail(at(path, k), "must be a number");
        out = o[k].get<double>();
        return true;
    }
    bool str(const json &o, const char *k, const std::string &path, std::string &out, bool required = true) {
        if (!o.contains(k)) return !required || fail(at(path, k), "required");
        if (!o[k].is_string() || o[k].get<std::string>().empty()) return fail(at(path, k), "must be a non-empty string");
        out = o[k];
        return true;
    }
    bool facing(const json &o, const std::string &path, int &out) {
        if (!o.contains("facing")) return true;   // default 0
        const json &f = o["facing"];
        if (!f.is_number_integer() || (f != 0 && f != 90 && f != 180 && f != 270))
            return fail(path + ".facing", "must be 0, 90, 180 or 270");
        out = f.get<int>();
        return true;
    }
    bool opens(const json &o, const std::string &path, int &out) {
        if (!o.contains("opens_at")) return true;   // default 1
        const json &v = o["opens_at"];
        if (!v.is_number_integer() || v < 1 || v > 3) return fail(path + ".opens_at", "must be 1, 2 or 3");
        out = v.get<int>();
        return true;
    }
    bool kit(const std::string &k, const std::string &path) {
        return catalog.kits.count(k) || fail(path + ".kit", "unknown kit " + k);
    }
    bool inside(double x, double z, const std::string &path) {
        if (x < 0 || z < 0 || x > w || z > d)
            return fail(path, "(" + num_text(x) + ", " + num_text(z) + ") is outside the plan's [0, " + num_text(w) +
                                  "] x [0, " + num_text(d) + "]");
        return true;
    }
    static std::string num_text(double v) {
        std::string s = std::to_string(v);
        s.erase(s.find_last_not_of('0') + 1);
        if (!s.empty() && s.back() == '.') s.pop_back();
        return s;
    }
    // id, format, version, size, styles: the head every plan has
    bool head(const json &def, const char *format, std::vector<std::string> &styles) {
        id = def.is_object() && def.contains("id") && def["id"].is_string() ? def["id"].get<std::string>() : "?";
        if (!def.is_object()) return fail("", "not an object");
        if (!def.contains("format") || def["format"] != format) return fail("format", std::string("must be ") + format);
        if (!def.contains("version") || def["version"] != 1) return fail("version", "must be 1");
        if (id == "?") return fail("id", "must be a string");
        const json *sz = def.contains("size") ? &def["size"] : nullptr;
        if (!sz || !sz->is_array() || sz->size() != 2 || !(*sz)[0].is_number() || !(*sz)[1].is_number() ||
            (*sz)[0].get<double>() <= 0 || (*sz)[1].get<double>() <= 0)
            return fail("size", "must be [w, d], two positive numbers (metres)");
        w = (*sz)[0];
        d = (*sz)[1];
        if (def.contains("styles")) {
            if (!def["styles"].is_array()) return fail("styles", "must be an array of style ids");
            for (size_t i = 0; i < def["styles"].size(); ++i) {
                if (!def["styles"][i].is_string()) return fail("styles[" + std::to_string(i) + "]", "must be a string");
                styles.push_back(def["styles"][i]);
            }
        }
        return true;
    }
    // [ { kit, x, z, rotation } ] under `key`
    bool placed(const json &def, const char *key, std::vector<PlacedKit> &out) {
        if (!def.contains(key)) return true;
        if (!def[key].is_array()) return fail(key, "must be an array");
        for (size_t i = 0; i < def[key].size(); ++i) {
            const json &e = def[key][i];
            const std::string p = std::string(key) + "[" + std::to_string(i) + "]";
            if (!e.is_object()) return fail(p, "must be an object");
            PlacedKit k;
            if (!str(e, "kit", p, k.kit) || !kit(k.kit, p) || !num(e, "x", p, k.x) || !num(e, "z", p, k.z)) return false;
            if (e.contains("rotation") && !num(e, "rotation", p, k.rotation)) return false;
            if (!opens(e, p, k.opens_at)) return false;
            if (!inside(k.x, k.z, p)) return false;
            out.push_back(k);
        }
        return true;
    }
    template <class T> bool unique(const std::vector<T> &items, const char *key) {
        for (size_t i = 0; i < items.size(); ++i) {
            for (size_t j = 0; j < i; ++j) {
                if (items[i].id == items[j].id)
                    return fail(std::string(key) + "[" + std::to_string(i) + "].id",
                                "duplicate id " + items[i].id + " (also " + key + "[" + std::to_string(j) + "])");
            }
        }
        return true;
    }
};

bool one_of(const std::string &s, std::initializer_list<const char *> set) {
    for (const char *x : set) if (s == x) return true;
    return false;
}

Result<TownPlan> parse_town(const json &def, const Catalog &catalog) {
    using R = Result<TownPlan>;
    Reader r{catalog, "", ""};
    TownPlan t;
    if (!r.head(def, "town_plan", t.styles)) return R::fail(r.err);
    t.id = r.id;
    t.w = r.w;
    t.d = r.d;
    if (!def.contains("level") || !def["level"].is_number_integer() || def["level"] < 1 || def["level"] > 3)
        return R::fail("plan " + t.id + ": level: must be 1, 2 or 3");
    t.level = def["level"];
    if (!r.placed(def, "walls", t.walls)) return R::fail(r.err);

    if (def.contains("streets")) {
        if (!def["streets"].is_array()) return R::fail("plan " + t.id + ": streets: must be an array");
        for (size_t i = 0; i < def["streets"].size(); ++i) {
            const json &e = def["streets"][i];
            const std::string p = "streets[" + std::to_string(i) + "]";
            if (!e.is_object()) { r.fail(p, "must be an object"); return R::fail(r.err); }
            Street s;
            if (!r.str(e, "kit", p, s.kit, false) || (!s.kit.empty() && !r.kit(s.kit, p)) ||
                !r.num(e, "width", p, s.width) || !r.opens(e, p, s.opens_at))
                return R::fail(r.err);
            if (s.width <= 0) { r.fail(p + ".width", "must be positive"); return R::fail(r.err); }
            if (!e.contains("points") || !e["points"].is_array() || e["points"].size() < 2) {
                r.fail(p + ".points", "must be at least two [x, z] points");
                return R::fail(r.err);
            }
            for (size_t k = 0; k < e["points"].size(); ++k) {
                const json &pt = e["points"][k];
                const std::string pp = p + ".points[" + std::to_string(k) + "]";
                if (!pt.is_array() || pt.size() != 2 || !pt[0].is_number() || !pt[1].is_number()) {
                    r.fail(pp, "must be [x, z]");
                    return R::fail(r.err);
                }
                if (!r.inside(pt[0], pt[1], pp)) return R::fail(r.err);
                s.points.push_back({pt[0].get<double>(), pt[1].get<double>()});
            }
            t.streets.push_back(std::move(s));
        }
    }

    if (def.contains("plots")) {
        if (!def["plots"].is_array()) return R::fail("plan " + t.id + ": plots: must be an array");
        for (size_t i = 0; i < def["plots"].size(); ++i) {
            const json &e = def["plots"][i];
            const std::string p = "plots[" + std::to_string(i) + "]";
            if (!e.is_object()) { r.fail(p, "must be an object"); return R::fail(r.err); }
            Plot pl;
            if (!r.str(e, "id", p, pl.id) || !r.num(e, "x", p, pl.x) || !r.num(e, "z", p, pl.z) ||
                !r.num(e, "w", p, pl.w) || !r.num(e, "d", p, pl.d) || !r.facing(e, p, pl.facing) ||
                !r.str(e, "size", p, pl.size) || !r.str(e, "baseline", p, pl.baseline, false) || !r.opens(e, p, pl.opens_at))
                return R::fail(r.err);
            const std::string label = p + " (" + pl.id + ")";
            if (!one_of(pl.size, {"small", "medium", "large"})) {
                r.fail(label + ".size", "unknown size " + pl.size + " (small, medium or large)");
                return R::fail(r.err);
            }
            if (pl.w <= 0 || pl.d <= 0) { r.fail(label, "w and d must be positive"); return R::fail(r.err); }
            if (!r.inside(pl.x, pl.z, label) || !r.inside(pl.x + pl.w, pl.z + pl.d, label)) return R::fail(r.err);
            for (size_t j = 0; j < t.plots.size(); ++j) {
                const Plot &o = t.plots[j];
                if (pl.x < o.x + o.w && o.x < pl.x + pl.w && pl.z < o.z + o.d && o.z < pl.z + pl.d) {
                    r.fail(label, "overlaps plots[" + std::to_string(j) + "] (" + o.id + ")");
                    return R::fail(r.err);
                }
            }
            t.plots.push_back(std::move(pl));
        }
        if (!r.unique(t.plots, "plots")) return R::fail(r.err);
    }
    return R::ok(std::move(t));
}

Result<RoomPlan> parse_room(const json &def, const Catalog &catalog) {
    using R = Result<RoomPlan>;
    Reader r{catalog, "", ""};
    RoomPlan rm;
    if (!r.head(def, "room_plan", rm.styles)) return R::fail(r.err);
    rm.id = r.id;
    rm.w = r.w;
    rm.d = r.d;
    if (!r.str(def, "building", "", rm.building) || !r.placed(def, "pieces", rm.pieces)) return R::fail(r.err);
    if (def.contains("anchors")) {
        if (!def["anchors"].is_array()) return R::fail("plan " + rm.id + ": anchors: must be an array");
        for (size_t i = 0; i < def["anchors"].size(); ++i) {
            const json &e = def["anchors"][i];
            const std::string p = "anchors[" + std::to_string(i) + "]";
            if (!e.is_object()) { r.fail(p, "must be an object"); return R::fail(r.err); }
            Anchor a;
            if (!r.str(e, "id", p, a.id) || !r.num(e, "x", p, a.x) || !r.num(e, "z", p, a.z) ||
                !r.str(e, "kind", p, a.kind) || !r.facing(e, p, a.facing))
                return R::fail(r.err);
            const std::string label = p + " (" + a.id + ")";
            if (!one_of(a.kind, {"seat", "stand", "counter", "bed"})) {
                r.fail(label + ".kind", "unknown kind " + a.kind + " (seat, stand, counter or bed)");
                return R::fail(r.err);
            }
            if (!r.inside(a.x, a.z, label)) return R::fail(r.err);
            rm.anchors.push_back(std::move(a));
        }
        if (!r.unique(rm.anchors, "anchors")) return R::fail(r.err);
    }
    return R::ok(std::move(rm));
}

// ---- town layouts (parsed here so a game that links only catalog + plans still loads them; core/town_layout.cpp grows them)
struct LayoutReader {
    std::string id, err;
    bool fail(const std::string &path, const std::string &what) {
        if (err.empty()) err = "plan " + id + ": " + path + ": " + what;
        return false;
    }
    bool num(const json &o, const char *k, const std::string &path, double &out, bool required = false) {
        if (!o.contains(k)) return !required || fail(path + k, "required");
        if (!o[k].is_number()) return fail(path + k, "must be a number");
        out = o[k].get<double>();
        return true;
    }
    bool pos(const json &o, const char *k, const std::string &path, double &out, bool required = false) {
        if (!num(o, k, path, out, required)) return false;
        return !o.contains(k) || out > 0 || fail(path + k, "must be positive");
    }
    bool kit(const json &o, const char *k, const std::string &path, std::string &out, const Catalog &cat, bool required) {
        if (!o.contains(k)) return !required || fail(path + k, "required");
        if (!o[k].is_string()) return fail(path + k, "must be a kit id");
        out = o[k];
        return cat.kits.count(out) || fail(path + k, "unknown kit " + out);
    }
    bool pair(const json &o, const char *k, const std::string &path, std::array<double, 2> &out) {
        if (!o.contains(k)) return true;
        const json &v = o[k];
        if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number() || v[0] <= 0 || v[1] <= 0)
            return fail(path + k, "must be [w, d], two positive numbers (metres)");
        out = {v[0].get<double>(), v[1].get<double>()};
        return true;
    }
    bool level(const json &o, const std::string &path, int &out) {
        if (!o.contains("opens_at")) return true;
        const json &v = o["opens_at"];
        if (!v.is_number_integer() || v < 1 || v > 3) return fail(path + "opens_at", "must be 1, 2 or 3");
        out = v;
        return true;
    }
    bool obj(const json &def, const char *k, const json *&out) {
        static const json empty = json::object();
        out = &empty;
        if (!def.contains(k)) return true;
        if (!def[k].is_object()) return fail(k, "must be an object");
        out = &def[k];
        return true;
    }
};

Result<TownLayout> parse_layout(const json &def, const Catalog &cat) {
    using R = Result<TownLayout>;
    LayoutReader r;
    TownLayout t;
    r.id = def.is_object() && def.contains("id") && def["id"].is_string() ? def["id"].get<std::string>() : "?";
    t.id = r.id;
    auto bad = [&] { return R::fail(r.err); };
    if (!def.is_object()) { r.fail("", "not an object"); return bad(); }
    if (!def.contains("format") || def["format"] != "town_layout") { r.fail("format", "must be town_layout"); return bad(); }
    if (!def.contains("version") || def["version"] != 1) { r.fail("version", "must be 1"); return bad(); }
    if (r.id == "?") { r.fail("id", "must be a string"); return bad(); }
    const json *sz = def.contains("size") ? &def["size"] : nullptr;
    if (!sz || !sz->is_array() || sz->size() != 2 || !(*sz)[0].is_number() || !(*sz)[1].is_number() || (*sz)[0] <= 0 ||
        (*sz)[1] <= 0) {
        r.fail("size", "must be [w, d], two positive numbers (metres)");
        return bad();
    }
    t.w = (*sz)[0];
    t.d = (*sz)[1];
    if (def.contains("styles")) {
        if (!def["styles"].is_array()) { r.fail("styles", "must be an array of style ids"); return bad(); }
        for (const json &s : def["styles"]) {
            if (!s.is_string()) { r.fail("styles", "must be an array of style ids"); return bad(); }
            t.styles.push_back(s);
        }
    }
    const json *sq, *wl, *st, *pl;
    if (!r.obj(def, "square", sq) || !r.num(*sq, "x", "square.", t.square_x, true) ||
        !r.num(*sq, "z", "square.", t.square_z, true) || !r.pos(*sq, "radius", "square.", t.square_r, true))
        return bad();
    if (t.square_x < 0 || t.square_z < 0 || t.square_x > t.w || t.square_z > t.d) {
        r.fail("square", "the centre is outside the plan");
        return bad();
    }
    if (!r.num(def, "back", "", t.back) || !r.num(def, "spill", "", t.spill)) return bad();
    if (t.spill < 0) { r.fail("spill", "must be 0 or more"); return bad(); }
    if (def.contains("gates")) {
        if (!def["gates"].is_array()) { r.fail("gates", "must be an array of bearings"); return bad(); }
        for (const json &g : def["gates"]) {
            if (!g.is_number()) { r.fail("gates", "must be an array of bearings"); return bad(); }
            t.gates.push_back(g);
        }
    }
    if (!def.contains("rings") || !def["rings"].is_array() || def["rings"].empty()) {
        r.fail("rings", "must be a non-empty array");
        return bad();
    }
    bool any_wall = false;
    for (size_t i = 0; i < def["rings"].size(); ++i) {
        const json &e = def["rings"][i];
        const std::string p = "rings[" + std::to_string(i) + "].";
        if (!e.is_object()) { r.fail(p.substr(0, p.size() - 1), "must be an object"); return bad(); }
        LayoutRing g;
        if (!r.level(e, p, g.opens_at) || !r.pos(e, "radius", p, g.radius, true) ||
            !r.num(e, "irregularity", p, g.irregularity))
            return bad();
        if (g.irregularity < 0 || g.irregularity > 0.5) { r.fail(p + "irregularity", "must be 0..0.5"); return bad(); }
        if (e.contains("wall")) {
            if (!e["wall"].is_boolean()) { r.fail(p + "wall", "must be true or false"); return bad(); }
            g.wall = e["wall"];
        }
        if (e.contains("free_plots")) {
            const json &f = e["free_plots"];
            if (!f.is_array() || f.size() != 2 || !f[0].is_number_integer() || !f[1].is_number_integer() || f[0] < 0 ||
                f[1] < f[0]) {
                r.fail(p + "free_plots", "must be [min, max], whole numbers, min <= max");
                return bad();
            }
            g.free_min = f[0];
            g.free_max = f[1];
        }
        if (g.radius <= t.square_r) { r.fail(p + "radius", "must be larger than the square's"); return bad(); }
        if (!t.rings.empty() && (g.opens_at <= t.rings.back().opens_at || g.radius <= t.rings.back().radius)) {
            r.fail(p.substr(0, p.size() - 1), "opens_at and radius must grow ring by ring");
            return bad();
        }
        any_wall = any_wall || g.wall;
        t.rings.push_back(g);
    }
    if (!r.obj(def, "walls", wl) || !r.kit(*wl, "segment", "walls.", t.wall_kit, cat, any_wall) ||
        !r.kit(*wl, "tower", "walls.", t.tower_kit, cat, false) || !r.kit(*wl, "gate", "walls.", t.gate_kit, cat, false) ||
        !r.pos(*wl, "length", "walls.", t.wall_length) || !r.pos(*wl, "tower_every", "walls.", t.tower_every) ||
        !r.pos(*wl, "thickness", "walls.", t.wall_thickness))
        return bad();
    if (!r.obj(def, "streets", st) || !r.kit(*st, "kit", "streets.", t.street_kit, cat, false) ||
        !r.kit(*st, "bridge", "streets.", t.bridge_kit, cat, false) || !r.pos(*st, "main_width", "streets.", t.main_width) ||
        !r.pos(*st, "lane_width", "streets.", t.lane_width) || !r.num(*st, "density", "streets.", t.density))
        return bad();
    if (t.density < 0) { r.fail("streets.density", "must be 0 or more"); return bad(); }
    if (!r.obj(def, "plots", pl) || !r.pair(*pl, "small", "plots.", t.small) || !r.pair(*pl, "medium", "plots.", t.medium) ||
        !r.pair(*pl, "large", "plots.", t.large) || !r.num(*pl, "gap", "plots.", t.gap) ||
        !r.num(*pl, "setback", "plots.", t.setback))
        return bad();
    if (t.gap < 0 || t.setback < 0) { r.fail("plots", "gap and setback must be 0 or more"); return bad(); }
    if (pl->contains("mix")) {
        const json &m = (*pl)["mix"];
        if (!m.is_array() || m.size() != 3 || !m[0].is_number() || !m[1].is_number() || !m[2].is_number() || m[0] < 0 ||
            m[1] < 0 || m[2] < 0 || m[0].get<double>() + m[1].get<double>() + m[2].get<double>() <= 0) {
            r.fail("plots.mix", "must be [small, medium, large], shares that are not all 0");
            return bad();
        }
        t.mix = {m[0].get<double>(), m[1].get<double>(), m[2].get<double>()};
    }
    if (def.contains("baselines")) {
        if (!def["baselines"].is_array()) { r.fail("baselines", "must be an array"); return bad(); }
        for (size_t i = 0; i < def["baselines"].size(); ++i) {
            const json &e = def["baselines"][i];
            const std::string p = "baselines[" + std::to_string(i) + "].";
            if (!e.is_object()) { r.fail(p.substr(0, p.size() - 1), "must be an object"); return bad(); }
            LayoutBaseline b;
            for (auto [k, out, req] : {std::tuple{"id", &b.id, true}, {"baseline", &b.baseline, true},
                                       {"size", &b.size, true}, {"near", &b.near, false}}) {
                if (!e.contains(k)) { if (req) { r.fail(p + k, "required"); return bad(); } continue; }
                if (!e[k].is_string()) { r.fail(p + k, "must be a string"); return bad(); }
                *out = e[k];
            }
            if (b.size != "small" && b.size != "medium" && b.size != "large") {
                r.fail(p + "size", "unknown size " + b.size + " (small, medium or large)");
                return bad();
            }
            if (b.near != "" && b.near != "square" && b.near != "gate" && b.near != "back") {
                r.fail(p + "near", "unknown near " + b.near + " (square, gate or back)");
                return bad();
            }
            if (b.baseline == "harbour") { r.fail(p + "baseline", "harbour is the generator's own"); return bad(); }
            if (!r.pos(e, "w", p, b.w) || !r.pos(e, "d", p, b.d) || !r.level(e, p, b.opens_at)) return bad();
            if (e.contains("yard")) {
                if (!e["yard"].is_boolean()) { r.fail(p + "yard", "must be true or false"); return bad(); }
                if (b.near != "back") { r.fail(p + "yard", "only the keep (a back baseline) has a yard"); return bad(); }
                b.yard = e["yard"];
            }
            for (const LayoutBaseline &o : t.baselines)
                if (o.id == b.id) { r.fail(p + "id", "duplicate id " + b.id); return bad(); }
            t.baselines.push_back(b);
        }
    }
    return R::ok(std::move(t));
}

template <class P, class Match> const P *pick(const std::vector<P> &plans, const std::string &style, uint64_t seed,
                                              Match match) {
    const P *best = nullptr;
    uint64_t best_score = 0;
    for (const P &p : plans) {
        if (!match(p)) continue;
        if (!style.empty() && !p.styles.empty() && std::find(p.styles.begin(), p.styles.end(), style) == p.styles.end())
            continue;
        const uint64_t score = plan_hash(p.id + "#" + std::to_string(seed));
        // ties (a 1 in 2^64 chance) go to the smaller id, so the input order never matters
        if (!best || score > best_score || (score == best_score && p.id < best->id)) { best = &p; best_score = score; }
    }
    return best;
}
} // namespace

uint64_t plan_hash(const std::string &bytes) {
    uint64_t h = 14695981039346656037ull;
    for (unsigned char c : bytes) { h ^= c; h *= 1099511628211ull; }
    h ^= h >> 33; h *= 0xff51afd7ed558ccdull;
    h ^= h >> 33; h *= 0xc4ceb9fe1a85ec53ull;
    h ^= h >> 33;
    return h;
}

Result<TownPlan> parse_town_plan(const json &def, const Catalog &catalog) {
    try { return parse_town(def, catalog); }
    catch (const std::exception &e) { return Result<TownPlan>::fail(std::string("town plan: ") + e.what()); }
}

Result<TownLayout> parse_town_layout(const json &def, const Catalog &catalog) {
    try { return parse_layout(def, catalog); }
    catch (const std::exception &e) { return Result<TownLayout>::fail(std::string("town layout: ") + e.what()); }
}

Result<RoomPlan> parse_room_plan(const json &def, const Catalog &catalog) {
    try { return parse_room(def, catalog); }
    catch (const std::exception &e) { return Result<RoomPlan>::fail(std::string("room plan: ") + e.what()); }
}

Plans load_plans(const Catalog &catalog) {
    Plans out;
    for (const auto &[id, e] : catalog.plans) {   // a std::map: already in id order
        const json &f = e.def.contains("format") ? e.def["format"] : json();
        if (f == "town_plan") {
            auto t = parse_town_plan(e.def, catalog);
            if (t) out.towns.push_back(std::move(t.value()));
            else out.errors.push_back(t.error());
        } else if (f == "room_plan") {
            auto r = parse_room_plan(e.def, catalog);
            if (r) out.rooms.push_back(std::move(r.value()));
            else out.errors.push_back(r.error());
        } else if (f == "town_layout") {
            auto l = parse_town_layout(e.def, catalog);
            if (l) out.layouts.push_back(std::move(l.value()));
            else out.errors.push_back(l.error());
        } else {
            out.errors.push_back("plan " + id + ": format: must be town_plan, room_plan or town_layout (" + e.file + ")");
        }
    }
    return out;
}

std::vector<const Plot *> plots_by_size(const TownPlan &plan, const std::string &size) {
    std::vector<const Plot *> out;
    for (const auto &p : plan.plots) if (p.size == size) out.push_back(&p);
    return out;
}

std::vector<const Anchor *> anchors(const RoomPlan &room, const std::string &kind) {
    std::vector<const Anchor *> out;
    for (const auto &a : room.anchors) if (a.kind == kind) out.push_back(&a);
    return out;
}

const TownPlan *pick_plan(const std::vector<TownPlan> &plans, int level, const std::string &style, uint64_t seed) {
    return pick(plans, style, seed, [level](const TownPlan &p) { return p.level == level; });
}

const RoomPlan *pick_plan(const std::vector<RoomPlan> &plans, const std::string &building, const std::string &style,
                          uint64_t seed) {
    return pick(plans, style, seed, [&building](const RoomPlan &p) { return p.building == building; });
}

} // namespace kitbash
