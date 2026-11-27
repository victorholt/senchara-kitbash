// town_layout_tests.cpp -- grow_town (core/town_layout.hpp) over core's town_grown layout on five sites x six seeds:
// the same inputs give the same bytes and other seeds other towns; no plot overlaps another plot, a street, a wall or
// the water; every plot fronts a street or the square; each level's free plots fall in the layout's range; every
// baseline is placed; a river site gets a bridge, a coast site harbour plots on the water side. Plus the layout and
// site validation errors, and a pinned hash of one town (the cross-platform guard: it must hold on every platform).
#include "core/town_layout.hpp"
#include "tests/test_main.hpp"

#include <algorithm>
#include <cmath>
#include <set>

using namespace kitbash;
using nlohmann::json;

namespace {
const std::string CORE = std::string(KITBASH_DATA_DIR) + "/core";
using Quad = std::array<Point, 4>;

double cross(Point o, Point a, Point b) { return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0]); }
double pt_seg(Point p, Point a, Point b) {
    const double dx = b[0] - a[0], dz = b[1] - a[1], l = dx * dx + dz * dz;
    const double t = l > 0 ? std::clamp(((p[0] - a[0]) * dx + (p[1] - a[1]) * dz) / l, 0.0, 1.0) : 0.0;
    return std::hypot(p[0] - a[0] - dx * t, p[1] - a[1] - dz * t);
}
bool inside(const Quad &q, Point p) {
    int pos = 0, neg = 0;
    for (int i = 0; i < 4; ++i) { const double c = cross(q[i], q[(i + 1) % 4], p); pos += c > 0; neg += c < 0; }
    return pos == 0 || neg == 0;
}
bool crosses(Point a, Point b, Point c, Point d) {
    const double d1 = cross(a, b, c), d2 = cross(a, b, d), d3 = cross(c, d, a), d4 = cross(c, d, b);
    return d1 * d2 < 0 && d3 * d4 < 0;
}
double quad_seg(const Quad &q, Point a, Point b) {
    if (inside(q, a) || inside(q, b)) return 0;
    double m = 1e9;
    for (int i = 0; i < 4; ++i) {
        const Point c = q[i], d = q[(i + 1) % 4];
        if (crosses(a, b, c, d)) return 0;
        m = std::min({m, pt_seg(a, c, d), pt_seg(b, c, d), pt_seg(c, a, b), pt_seg(d, a, b)});
    }
    return m;
}
double quad_line(const Quad &q, const std::vector<Point> &l) {
    double m = 1e9;
    for (size_t i = 0; i + 1 < l.size(); ++i) m = std::min(m, quad_seg(q, l[i], l[i + 1]));
    return m;
}
bool overlap(const Quad &a, const Quad &b) {   // separating axes, 1 cm of slack
    for (const Quad *q : {&a, &b})
        for (int i = 0; i < 2; ++i) {
            const double ax = -((*q)[i + 1][1] - (*q)[i][1]), az = (*q)[i + 1][0] - (*q)[i][0];
            const double l = std::hypot(ax, az);
            double a0 = 1e18, a1 = -1e18, b0 = 1e18, b1 = -1e18;
            for (const Point &p : a) { const double v = (p[0] * ax + p[1] * az) / l; a0 = std::min(a0, v); a1 = std::max(a1, v); }
            for (const Point &p : b) { const double v = (p[0] * ax + p[1] * az) / l; b0 = std::min(b0, v); b1 = std::max(b1, v); }
            if (a1 <= b0 + 0.01 || b1 <= a0 + 0.01) return false;
        }
    return true;
}
double line_dist(const std::vector<Point> &l, Point p) {
    double m = 1e9;
    for (size_t i = 0; i + 1 < l.size(); ++i) m = std::min(m, pt_seg(p, l[i], l[i + 1]));
    return m;
}
// the sea's side of a shoreline, as the generator decides it (the nearest segment's side)
bool sea_side(const Site &s, Point p) {
    double best = 1e9;
    size_t bi = 0;
    for (size_t i = 0; i + 1 < s.coast.size(); ++i) {
        const double d = pt_seg(p, s.coast[i], s.coast[i + 1]);
        if (d < best) best = d, bi = i;
    }
    const Point a = s.coast[bi], b = s.coast[bi + 1];
    const double sx = std::sin(s.coast_water * M_PI / 180), sz = -std::cos(s.coast_water * M_PI / 180);
    const double side = cross(a, b, p), seaside = -(b[1] - a[1]) * sx + (b[0] - a[0]) * sz;
    return (side > 0) == (seaside > 0);
}

struct Case { std::string name; json site; };

void judge(const TownLayout &L, const Case &cs, uint64_t seed, int &bridges, int &harbours) {
    const Site site = parse_site(cs.site).value();
    const GrownTown t = grow_town(L, site, seed);
    const std::string tag = cs.name + " seed " + std::to_string(seed) + ": ";
    CHECK(town_json(t).dump() == town_json(grow_town(L, site, seed)).dump(), tag + "the same inputs give the same bytes");

    std::vector<Quad> q;
    for (const GrownPlot &p : t.plots) q.push_back(p.corners());
    std::string bad;
    for (size_t i = 0; i < q.size() && bad.empty(); ++i)
        for (size_t j = 0; j < i && bad.empty(); ++j)
            if (overlap(q[i], q[j])) bad = t.plots[i].id + " overlaps " + t.plots[j].id;
    CHECK(bad.empty(), tag + "no plot overlaps another: " + bad);

    for (size_t i = 0; i < q.size() && bad.empty(); ++i)
        for (const Street &s : t.streets)
            if (quad_line(q[i], s.points) < s.width / 2 - 0.01) { bad = t.plots[i].id + " is on a street"; break; }
    CHECK(bad.empty(), tag + "no plot overlaps a street: " + bad);

    // wall pieces (segments, gates) run `length` along local +x from their origin
    std::vector<std::array<Point, 2>> wall;
    for (const PlacedKit &w : t.walls) {
        if (w.kit != L.wall_kit && w.kit != L.gate_kit) continue;
        const double r = w.rotation * M_PI / 180;
        wall.push_back({Point{w.x, w.z}, Point{w.x + L.wall_length * std::cos(r), w.z - L.wall_length * std::sin(r)}});
    }
    for (size_t i = 0; i < q.size() && bad.empty(); ++i)
        for (const auto &w : wall)
            if (quad_seg(q[i], w[0], w[1]) < L.wall_thickness / 2) { bad = t.plots[i].id + " is on the wall"; break; }
    CHECK(!wall.empty() && bad.empty(), tag + "there are walls, and no plot is on one: " + bad);

    for (size_t i = 0; i < q.size() && bad.empty(); ++i) {
        if (!site.river.empty() && quad_line(q[i], site.river) < site.river_width / 2) bad = t.plots[i].id + " is in the river";
        if (!site.coast.empty())
            for (const Point &p : q[i]) if (sea_side(site, p)) bad = t.plots[i].id + " is in the sea";
    }
    CHECK(bad.empty(), tag + "no plot is in the water: " + bad);

    // frontage: a street (or the square's edge) runs along every plot's front, `setback` from the street's edge
    for (size_t i = 0; i < q.size() && bad.empty(); ++i) {
        bool front = false;
        for (const Street &s : t.streets)   // ... a street already there when the plot opens
            front = front || (s.opens_at <= t.plots[i].opens_at && quad_line(q[i], s.points) <= s.width / 2 + L.setback + 0.1);
        double dsq = 1e9;
        for (int k = 0; k < 4; ++k) dsq = std::min(dsq, pt_seg({t.square_x, t.square_z}, q[i][k], q[i][(k + 1) % 4]));
        front = front || dsq <= t.square_r + L.setback + 0.1;
        if (!front) bad = t.plots[i].id + " fronts no street";
    }
    CHECK(bad.empty(), tag + "every plot fronts a street (open by its level) or the square: " + bad);

    for (const LayoutRing &r : L.rings) {
        int n = 0;
        for (const GrownPlot &p : t.plots) n += p.baseline.empty() && p.opens_at == r.opens_at;
        CHECK(n >= r.free_min && n <= r.free_max, tag + "level " + std::to_string(r.opens_at) + " has " + std::to_string(n) +
                                                      " free plots (want " + std::to_string(r.free_min) + ".." +
                                                      std::to_string(r.free_max) + ")");
    }
    std::set<std::string> ids;
    for (const GrownPlot &p : t.plots) ids.insert(p.id);
    CHECK(ids.size() == t.plots.size(), tag + "plot ids are unique");
    for (const LayoutBaseline &b : L.baselines) CHECK(ids.count(b.id), tag + "baseline " + b.id + " is placed");
    CHECK(t.missing.empty(), tag + "no baseline is missing");

    for (const Bridge &b : t.bridges) {
        ++bridges;
        CHECK(line_dist(site.river, b.a) >= site.river_width / 2 && line_dist(site.river, b.b) >= site.river_width / 2,
              tag + "a bridge starts and ends on dry land");
        bool spans = false;
        for (size_t i = 0; i + 1 < site.river.size(); ++i) spans = spans || crosses(b.a, b.b, site.river[i], site.river[i + 1]);
        CHECK(spans, tag + "a bridge spans the river");
    }
    for (const GrownPlot &p : t.plots) {
        if (p.baseline != "harbour") continue;
        ++harbours;
        // a quay plot sits between its quay and the water, its front turned from the sea
        const double fx = std::sin(p.facing * M_PI / 180), fz = -std::cos(p.facing * M_PI / 180);
        const double sx = std::sin(site.coast_water * M_PI / 180), sz = -std::cos(site.coast_water * M_PI / 180);
        CHECK(fx * sx + fz * sz < 0 && line_dist(site.coast, {p.x, p.z}) < L.medium[1] * 1.1 + 3,
              tag + p.id + " is on the water side of its quay");
    }
}

void layout_error(const Catalog &c, const json &base, const char *pointer, const json &value, const std::string &expect) {
    json def = base;
    def[json::json_pointer(pointer)] = value;
    auto r = parse_town_layout(def, c);
    CHECK(!r && r.error() == expect, std::string(pointer) + " -> " + (r ? "accepted" : r.error()) + " (want: " + expect + ")");
}
} // namespace

int main() {
    auto cat = Catalog::load({CORE});
    CHECK(cat, "core loads: " + cat.error());
    if (!cat) return kbtest::finish();
    const Plans plans = load_plans(cat.value());
    CHECK(plans.errors.empty(), "every core plan loads" + (plans.errors.empty() ? std::string() : ": " + plans.errors[0]));
    const TownLayout *L = nullptr;
    for (const TownLayout &l : plans.layouts) if (l.id == "core:town_grown") L = &l;
    CHECK(L, "core:town_grown is a layout");
    if (!L) return kbtest::finish();

    const std::vector<Case> cases = {
        {"plain", json::object()},
        {"roads", {{"roads", {180, 60, 300}}}},
        {"rise", {{"roads", {270, 180}}, {"rise", 90}}},
        {"river", {{"roads", {180, 90, 290}}, {"river", {{"points", {{165, 0}, {176, 66}, {163, 132}, {181, 220}}}, {"width", 12}}}}},
        {"coast", {{"roads", {180, 290, 10}}, {"coast", {{"points", {{176, 0}, {165, 110}, {181, 220}}}, {"water", 90}}}}},
    };
    for (const Case &cs : cases) {
        int bridges = 0, harbours = 0;
        std::set<std::string> towns;
        for (uint64_t seed = 1; seed <= 6; ++seed) {
            judge(*L, cs, seed, bridges, harbours);
            towns.insert(town_json(grow_town(*L, parse_site(cs.site).value(), seed)).dump());
        }
        CHECK(towns.size() == 6, cs.name + ": six seeds give six different towns");
        if (cs.name == "river") CHECK(bridges >= 6, "river: every seed bridges the river (" + std::to_string(bridges) + ")");
        else CHECK(bridges == 0, cs.name + ": no river, no bridge");
        if (cs.name == "coast") CHECK(harbours >= 6, "coast: every seed has harbour plots (" + std::to_string(harbours) + ")");
        else CHECK(harbours == 0, cs.name + ": no coast, no harbour");
    }

    // the cross-platform guard: this town's bytes, hashed. A deliberate change to the generator re-pins it; a drift on
    // another platform (libm, FP contraction, iteration order) fails it.
    const std::string pinned = town_json(grow_town(*L, Site{}, 42)).dump();
    CHECK(plan_hash(pinned) == 1633903559066799872ull, "seed 42's town hashes to its pin: " + std::to_string(plan_hash(pinned)));

    // validation
    const json base = cat.value().plans.at("core:town_grown").def;
    CHECK(parse_town_layout(base, cat.value()), "the fixture parses");
    layout_error(cat.value(), base, "/format", "town_plan", "plan core:town_grown: format: must be town_layout");
    layout_error(cat.value(), base, "/square/radius", -1, "plan core:town_grown: square.radius: must be positive");
    layout_error(cat.value(), base, "/square/x", 500, "plan core:town_grown: square: the centre is outside the plan");
    layout_error(cat.value(), base, "/rings/1/radius", 30,
                 "plan core:town_grown: rings[1]: opens_at and radius must grow ring by ring");
    layout_error(cat.value(), base, "/rings/0/free_plots", json::array({5, 2}),
                 "plan core:town_grown: rings[0].free_plots: must be [min, max], whole numbers, min <= max");
    layout_error(cat.value(), base, "/walls/segment", "core:no_such", "plan core:town_grown: walls.segment: unknown kit core:no_such");
    layout_error(cat.value(), base, "/baselines/1/near", "moon",
                 "plan core:town_grown: baselines[1].near: unknown near moon (square, gate or back)");
    layout_error(cat.value(), base, "/baselines/1/id", "keep", "plan core:town_grown: baselines[1].id: duplicate id keep");
    layout_error(cat.value(), base, "/plots/mix", json::array({0, 0, 0}),
                 "plan core:town_grown: plots.mix: must be [small, medium, large], shares that are not all 0");
    CHECK(!parse_site(json{{"river", {{"points", {{0, 0}}}, {"width", 5}}}}) &&
              parse_site(json{{"river", {{"points", {{0, 0}}}, {"width", 5}}}}).error() ==
                  "site: river.points: must be at least two [x, z] points",
          "a one-point river is refused");
    CHECK(!parse_site(json{{"coast", {{"points", {{0, 0}, {1, 1}}}}}}), "a coast without its water bearing is refused");
    return kbtest::finish();
}
