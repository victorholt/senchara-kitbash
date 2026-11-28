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

// how far `p` is from the water's edge (negative in it)
double water_clear(const Site &s, Point p) {
    double c = 1e9;
    if (!s.river.empty()) c = std::min(c, line_dist(s.river, p) - s.river_width / 2);
    if (!s.coast.empty()) c = std::min(c, sea_side(s, p) ? -line_dist(s.coast, p) : line_dist(s.coast, p));
    return c;
}
double seg_seg(Point a, Point b, Point c, Point d) {
    if (crosses(a, b, c, d)) return 0;
    return std::min({pt_seg(a, c, d), pt_seg(b, c, d), pt_seg(c, a, b), pt_seg(d, a, b)});
}
using Piece = std::array<Point, 2>;
Piece piece(const PlacedKit &w, double len) {
    const double r = w.rotation * M_PI / 180;
    return {Point{w.x, w.z}, Point{w.x + len * std::cos(r), w.z - len * std::sin(r)}};
}
double dist(Point a, Point b) { return std::hypot(a[0] - b[0], a[1] - b[1]); }

// the owner's wall rule: every ring is one closed loop broken only by gates, unless it ends on water (both ends of
// the break); rings never cross each other or themselves and stand at least 8 m apart; a gate only where a main
// street crosses; every piece in the plan. Returns the first problem ("" = none).
std::string wall_rule(const TownLayout &L, const Site &site, const GrownTown &t) {
    const double Lw = L.wall_length, near_water = L.wall_thickness / 2 + 3 + Lw + 0.5;
    std::vector<std::vector<Piece>> rings;
    std::vector<std::vector<char>> gates;
    std::vector<int> level;
    for (const PlacedKit &w : t.walls) {
        if (w.kit != L.wall_kit && w.kit != L.gate_kit) continue;
        if (level.empty() || level.back() != w.opens_at) { level.push_back(w.opens_at); rings.emplace_back(); gates.emplace_back(); }
        rings.back().push_back(piece(w, Lw));
        gates.back().push_back(w.kit == L.gate_kit && !L.gate_kit.empty());
    }
    int walled = -(int)t.dropped_rings.size();   // a ring that cannot close is dropped whole, and said so
    for (const LayoutRing &r : L.rings) walled += r.wall;
    if ((int)rings.size() != walled) return "rings with walls: " + std::to_string(rings.size()) + ", want " + std::to_string(walled);
    auto main_crosses = [&](Point a, Point b) {
        for (const Street &s : t.streets)
            if (s.width >= L.main_width - 1e-9)
                for (size_t i = 0; i + 1 < s.points.size(); ++i) if (crosses(a, b, s.points[i], s.points[i + 1])) return true;
        return false;
    };
    for (size_t r = 0; r < rings.size(); ++r) {
        const auto &R = rings[r];
        const std::string tag = "ring " + std::to_string(level[r]) + ": ";
        for (const Piece &p : R)
            for (const Point &e : p)
                if (e[0] < -0.01 || e[1] < -0.01 || e[0] > L.w + 0.01 || e[1] > L.d + 0.01) return tag + "a piece leaves the plan";
        for (const Piece &p : R) {   // walls stop at the near bank: none hops the river
            const Point mid{(p[0][0] + p[1][0]) / 2, (p[0][1] + p[1][1]) / 2};
            for (size_t i = 0; i + 1 < site.river.size(); ++i)
                if (crosses({t.square_x, t.square_z}, mid, site.river[i], site.river[i + 1])) return tag + "a piece across the river";
        }
        for (size_t k = 0; k < R.size(); ++k) {
            if (gates[r][k] && !main_crosses(R[k][0], R[k][1])) return tag + "a gate where no main street crosses";
            // the break after piece k: none when the next piece starts where this one ends, or (the short closing chord's
            // piece, laid back to end on the ring's start) starts on this one
            const Piece &nx = R[(k + 1) % R.size()];
            const Point end = R[k][1], next = nx[0];
            if (dist(end, next) < 0.01 || pt_seg(next, R[k][0], R[k][1]) < 0.01) continue;
            // a gate's opening (no gate kit): no wider than a main street and a piece, a main street through it
            if (L.gate_kit.empty() && dist(end, next) <= L.main_width + Lw && main_crosses(end, next)) continue;
            if (water_clear(site, end) < near_water && water_clear(site, next) < near_water) continue;
            return tag + "broken at (" + std::to_string(end[0]) + ", " + std::to_string(end[1]) + ") -> (" +
                   std::to_string(next[0]) + ", " + std::to_string(next[1]) + "), not by a gate or water";
        }
        for (size_t i = 0; i < R.size(); ++i)
            for (size_t j = i + 2; j < R.size(); ++j) {
                if (i == 0 && j + 1 == R.size()) continue;   // the closing piece meets the first
                const Point a = R[i][0], b = R[i][1], c = R[j][0], d = R[j][1];   // a proper crossing, past rounding
                if (cross(a, b, c) * cross(a, b, d) < -1e-9 && cross(c, d, a) * cross(c, d, b) < -1e-9)
                    return tag + "crosses itself (pieces " + std::to_string(i) + " and " + std::to_string(j) + " of " +
                           std::to_string(R.size()) + ")";
            }
        for (size_t o = 0; o < r; ++o) {
            double m = 1e9;
            Point at{};
            for (const Piece &a : R)
                for (const Piece &b : rings[o]) {
                    const double d = seg_seg(a[0], a[1], b[0], b[1]);
                    if (d < m) m = d, at = a[0];
                }
            if (m < 8)
                return tag + std::to_string(m) + " m from ring " + std::to_string(level[o]) + " at (" + std::to_string(at[0]) +
                       ", " + std::to_string(at[1]) + ") (want >= 8)";
        }
    }
    return "";
}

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

bool proper_cross(Point a, Point b, Point c, Point d) {   // crossing, past rounding (touching is not)
    return cross(a, b, c) * cross(a, b, d) < -1e-9 && cross(c, d, a) * cross(c, d, b) < -1e-9;
}

// the keep's yard: one run of pieces with a single gate (or opening); closed and 8 m inside every ring, or (merged)
// both ends on the core wall; it crosses no ring, no street, and no plot but the keep's stands on it
std::string yard_rule(const TownLayout &L, const GrownTown &t) {
    const double Lw = L.wall_length;
    std::vector<Piece> Y, ring;
    int gates = 0;
    for (const PlacedKit &w : t.yard) {
        if (w.kit == L.wall_kit || w.kit == L.gate_kit) Y.push_back(piece(w, Lw));
        gates += w.kit == L.gate_kit && !L.gate_kit.empty();
    }
    for (const PlacedKit &w : t.walls) if (w.kit == L.wall_kit || w.kit == L.gate_kit) ring.push_back(piece(w, Lw));
    if (Y.empty()) return "no yard";
    int openings = 0;
    for (size_t k = 0; k + 1 < Y.size(); ++k) {
        const Point end = Y[k][1], next = Y[k + 1][0];
        if (dist(end, next) < 0.01 || pt_seg(next, Y[k][0], Y[k][1]) < 0.01) continue;
        if (L.gate_kit.empty() && dist(end, next) <= Lw + 0.01) { ++openings; continue; }
        return "the yard is broken between pieces " + std::to_string(k) + " and " + std::to_string(k + 1);
    }
    if (gates + openings != 1) return "the yard has " + std::to_string(gates + openings) + " gates (want 1)";
    auto on_ring = [&](Point p) {
        for (const Piece &r : ring) if (pt_seg(p, r[0], r[1]) < 0.05) return true;
        return false;
    };
    if (t.yard_merged) {
        if (!on_ring(Y.front()[0]) || !on_ring(Y.back()[1])) return "a merged yard's ends are not on the core wall";
    } else {
        if (dist(Y.back()[1], Y.front()[0]) > 0.01) return "the yard does not close";
        for (const Piece &y : Y)
            for (const Piece &r : ring)
                if (seg_seg(y[0], y[1], r[0], r[1]) < 8) return "a closed yard within 8 m of a ring";
    }
    for (const Piece &y : Y) {
        for (const Piece &r : ring) if (proper_cross(y[0], y[1], r[0], r[1])) return "the yard crosses a ring";
        for (const Street &s : t.streets)
            for (size_t i = 0; i + 1 < s.points.size(); ++i)
                if (proper_cross(y[0], y[1], s.points[i], s.points[i + 1])) return "a street crosses the yard";
        for (const GrownPlot &p : t.plots)
            if (p.baseline != "keep" && quad_seg(p.corners(), y[0], y[1]) < L.wall_thickness / 2)
                return p.id + " stands on the yard wall";
    }
    return "";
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

    // the wall rule over 40 seeds a site (the five, and a wide river), on core's layout and on a citadel like a game's (every ring walled, 8 m stone
    // pieces 3 m thick, a gate kit)
    TownLayout cit = *L;
    for (LayoutRing &r : cit.rings) r.wall = true;
    cit.wall_length = 8, cit.wall_thickness = 3, cit.tower_every = 40, cit.gate_kit = "core:palisade";
    std::vector<Case> wall_cases = cases;   // + a game's wide-river citadel (Tapestry's North Havenham, as its scene traced it)
    wall_cases.push_back({"havenham", {{"roads", {90.0, 270.0, 209.999969}}, {"rise", 132.722717},
        {"river", {{"width", 32.595982}, {"points", {{226.681931, 73.813332}, {214.130432, 46.565216}, {212.111115, 40.277779},
            {208.839996, 34.959999}, {206.087723, 29.105263}, {204.064514, 22.645161}, {200.0, 18.166666}, {195.440674, 14.423729},
            {189.163269, 12.22449}, {183.578949, 9.526316}, {177.600006, 7.533333}, {171.608688, 5.347826}, {143.675446, -5.594476}}}}}}});
    for (const TownLayout *lay : {L, (const TownLayout *)&cit}) {
        int towns = 0, drops = 0;
        std::string bad;
        for (const Case &cs : wall_cases)
            for (uint64_t seed = 1; seed <= 40; ++seed) {
                const Site site = parse_site(cs.site).value();
                const GrownTown t = grow_town(*lay, site, seed);
                const std::string why = wall_rule(*lay, site, t);
                drops += (int)t.dropped_rings.size();
                for (const DroppedRing &d : t.dropped_rings)
                    std::printf("  %s seed %d: ring %d dropped: %s\n", cs.name.c_str(), (int)seed, d.opens_at, d.reason.c_str());
                ++towns;
                if (!why.empty() && bad.empty()) bad = cs.name + " seed " + std::to_string(seed) + ": " + why;
            }
        CHECK(towns == 240 && bad.empty(), std::string(lay == L ? "core" : "citadel") +
                                               ": every ring closed but at gates and water, 8 m apart, uncrossed: " + bad);
        std::printf("%s: %d towns, %d rings dropped\n", lay == L ? "core" : "citadel", towns, drops);
    }

    // the keep's yard (a `yard: true` keep), on both layouts over the same sites and seeds
    for (const TownLayout *base : {L, (const TownLayout *)&cit}) {
        TownLayout lay = *base;
        for (LayoutBaseline &b : lay.baselines) if (b.near == "back") { b.yard = true; break; }
        int towns = 0, merged = 0, closed = 0;
        std::string bad;
        for (const Case &cs : wall_cases)
            for (uint64_t seed = 1; seed <= 40; ++seed) {
                const Site site = parse_site(cs.site).value();
                const GrownTown t = grow_town(lay, site, seed);
                bool keep = false;
                for (const GrownPlot &p : t.plots) keep = keep || p.baseline == "keep";
                ++towns;
                if (!keep) continue;
                (t.yard_merged ? merged : closed) += 1;
                std::string why = yard_rule(lay, t);
                if (why.empty()) why = wall_rule(lay, site, t);
                if (why.empty() && !town_json(t).contains("yard")) why = "no yard in the JSON";
                if (!why.empty() && bad.empty()) bad = cs.name + " seed " + std::to_string(seed) + ": " + why;
            }
        const std::string name = base == L ? "core" : "citadel";
        std::printf("%s yards: %d merged into the core wall, %d closed\n", name.c_str(), merged, closed);
        CHECK(merged + closed >= towns * 3 / 4 && bad.empty(), name + ": every keep has its yard, whole, crossing nothing: " + bad);
    }
    {   // a keep plot well inside a big core: the yard stands alone, closed, 8 m in
        TownLayout lay = cit;
        for (LayoutBaseline &b : lay.baselines) if (b.near == "back") { b.yard = true; b.w = 12; b.d = 10; break; }
        lay.rings[0].radius = 52, lay.rings[1].radius = 70, lay.rings[2].radius = 88;
        int closed = 0;
        std::string bad;
        for (uint64_t seed = 1; seed <= 40; ++seed) {
            const GrownTown t = grow_town(lay, Site{}, seed);
            if (t.yard.empty() || t.yard_merged) continue;
            ++closed;
            const std::string why = yard_rule(lay, t);
            if (!why.empty() && bad.empty()) bad = "seed " + std::to_string(seed) + ": " + why;
        }
        CHECK(closed > 0 && bad.empty(), "a small keep's yard stands closed inside the core (" + std::to_string(closed) + " towns): " + bad);
    }
    {   // the planted defect: a yard piece gone reds
        TownLayout lay = cit;
        for (LayoutBaseline &b : lay.baselines) if (b.near == "back") { b.yard = true; break; }
        GrownTown t = grow_town(lay, Site{}, 3);
        CHECK(yard_rule(lay, t).empty(), "the planted yard starts clean: " + yard_rule(lay, t));
        t.yard.erase(t.yard.begin() + 3);
        t.yard.erase(t.yard.begin() + 3);
        CHECK(!yard_rule(lay, t).empty(), "a yard with pieces gone reds");
    }

    // the rule reds on planted defects: a partial arc (a ring's middle pieces gone), a gate on plain wall
    {
        const Site plain{};
        GrownTown t = grow_town(cit, plain, 3);
        CHECK(wall_rule(cit, plain, t).empty(), "the planted towns start clean");
        GrownTown arc = t;
        size_t first = 0;
        while (first < arc.walls.size() && arc.walls[first].opens_at != 3) ++first;
        arc.walls.erase(arc.walls.begin() + (long)first + 6, arc.walls.begin() + (long)first + 12);
        const std::string a = wall_rule(cit, plain, arc);
        CHECK(a.find("broken") != std::string::npos, "a partial arc reds: " + a);
        GrownTown gate = t;
        for (PlacedKit &w : gate.walls)
            if (w.kit == cit.wall_kit && w.opens_at == 3) { w.kit = cit.gate_kit; break; }
        const std::string g = wall_rule(cit, plain, gate);
        CHECK(g.find("gate") != std::string::npos, "a gate on plain wall reds: " + g);
    }
    // a ring that cannot close (a plan too small for three walls 8 m apart) is dropped whole and said so
    {
        TownLayout tiny = cit;
        tiny.w = tiny.d = 60;
        tiny.square_x = tiny.square_z = 30;
        int dropped = 0;
        std::string bad;
        for (uint64_t seed = 1; seed <= 6; ++seed) {
            const GrownTown t = grow_town(tiny, Site{}, seed);
            dropped += (int)t.dropped_rings.size();
            const std::string why = wall_rule(tiny, Site{}, t);
            if (!why.empty() && bad.empty()) bad = "seed " + std::to_string(seed) + ": " + why;
            if (!t.dropped_rings.empty() && !town_json(t).contains("dropped_rings")) bad = "dropped_rings missing from the JSON";
        }
        CHECK(dropped > 0 && bad.empty(), "a cramped citadel drops " + std::to_string(dropped) + " rings whole, no fragment left: " + bad);
    }

    // the cross-platform guard: this town's bytes, hashed (re-pinned 2026-11-27: closed rings, 8 m clearance). A deliberate change to the generator re-pins it; a drift on
    // another platform (libm, FP contraction, iteration order) fails it.
    const std::string pinned = town_json(grow_town(*L, Site{}, 42)).dump();
    CHECK(plan_hash(pinned) == 1085177724592254430ull, "seed 42's town hashes to its pin: " + std::to_string(plan_hash(pinned)));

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
    layout_error(cat.value(), base, "/baselines/0/yard", "yes", "plan core:town_grown: baselines[0].yard: must be true or false");
    layout_error(cat.value(), base, "/baselines/1/yard", true,
                 "plan core:town_grown: baselines[1].yard: only the keep (a back baseline) has a yard");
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
