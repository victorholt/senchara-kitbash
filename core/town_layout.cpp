#include "core/town_layout.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace kitbash {
namespace {
using nlohmann::json;
constexpr double PI = 3.14159265358979323846;
constexpr double INF = std::numeric_limits<double>::infinity();

// ---- math that gives the same bits everywhere: only + - * /, sqrt, floor, fabs (all exact or correctly rounded)
double wrap(double a) { return a - std::floor(a / (2 * PI) + 0.5) * (2 * PI); }   // -> [-pi, pi)
double dsin(double a) {
    a = wrap(a);
    if (a > PI / 2) a = PI - a;
    else if (a < -PI / 2) a = -PI - a;
    const double x2 = a * a;
    double term = a, sum = a;
    for (int n = 1; n <= 10; ++n) { term *= -x2 / ((2.0 * n) * (2.0 * n + 1)); sum += term; }
    return sum;
}
double dcos(double a) { return dsin(a + PI / 2); }
double datan01(double t) {   // atan on [0, 1]
    double off = 0;
    if (t > 0.41421356237309503) { off = PI / 4; t = (t - 1) / (t + 1); }   // |t| <= tan(pi/8)
    const double t2 = t * t;
    double p = t, sum = t;
    for (int n = 1; n <= 22; ++n) { p *= -t2; sum += p / (2 * n + 1); }
    return off + sum;
}
double datan2(double y, double x) {
    const double ax = std::fabs(x), ay = std::fabs(y);
    if (ax == 0 && ay == 0) return 0;
    double a = ax >= ay ? datan01(ay / ax) : PI / 2 - datan01(ax / ay);
    if (x < 0) a = PI - a;
    return y < 0 ? -a : a;
}
double rad(double deg) { return deg * (PI / 180); }
double deg360(double r) { double d = r * (180 / PI); d -= std::floor(d / 360) * 360; return d >= 360 ? 0 : d; }

// ---- 2D geometry in the x-z plane. A math angle `a` points along (cos a, sin a); a bearing b along (sin b, -cos b),
// i.e. a = b - pi/2.
struct V { double x = 0, z = 0; };
V operator+(V a, V b) { return {a.x + b.x, a.z + b.z}; }
V operator-(V a, V b) { return {a.x - b.x, a.z - b.z}; }
V operator*(V a, double k) { return {a.x * k, a.z * k}; }
double dot(V a, V b) { return a.x * b.x + a.z * b.z; }
double cross(V a, V b) { return a.x * b.z - a.z * b.x; }
double len(V a) { return std::sqrt(dot(a, a)); }
V unit(double a) { return {dcos(a), dsin(a)}; }
double ang(V v) { return datan2(v.z, v.x); }
double bearing_ang(double deg) { return rad(deg) - PI / 2; }
V perp(V v) { return {-v.z, v.x}; }
V norm(V v) { const double l = len(v); return l > 0 ? v * (1 / l) : V{1, 0}; }

V near_seg(V p, V a, V b) {
    const V ab = b - a;
    const double l = dot(ab, ab);
    const double t = l > 0 ? std::clamp(dot(p - a, ab) / l, 0.0, 1.0) : 0.0;
    return a + ab * t;
}
double pt_seg(V p, V a, V b) { return len(p - near_seg(p, a, b)); }
bool seg_cross(V a, V b, V c, V d) {   // proper crossing (touching is the distance tests' business)
    const double d1 = cross(b - a, c - a), d2 = cross(b - a, d - a), d3 = cross(d - c, a - c), d4 = cross(d - c, b - c);
    return ((d1 > 0 && d2 < 0) || (d1 < 0 && d2 > 0)) && ((d3 > 0 && d4 < 0) || (d3 < 0 && d4 > 0));
}
double seg_seg(V a, V b, V c, V d) {
    if (seg_cross(a, b, c, d)) return 0;
    return std::min({pt_seg(a, c, d), pt_seg(b, c, d), pt_seg(c, a, b), pt_seg(d, a, b)});
}
double line_dist(const std::vector<V> &l, V p) {
    double m = INF;
    for (size_t i = 0; i + 1 < l.size(); ++i) m = std::min(m, pt_seg(p, l[i], l[i + 1]));
    return m;
}
V line_near(const std::vector<V> &l, V p) {
    double m = INF;
    V best = l.empty() ? p : l[0];
    for (size_t i = 0; i + 1 < l.size(); ++i) {
        const V q = near_seg(p, l[i], l[i + 1]);
        if (len(p - q) < m) m = len(p - q), best = q;
    }
    return best;
}
bool line_crosses(const std::vector<V> &l, V a, V b) {
    for (size_t i = 0; i + 1 < l.size(); ++i) if (seg_cross(a, b, l[i], l[i + 1])) return true;
    return false;
}

using Quad = std::array<V, 4>;
bool in_quad(const Quad &q, V p) {
    int pos = 0, neg = 0;
    for (int i = 0; i < 4; ++i) {
        const double c = cross(q[(i + 1) % 4] - q[i], p - q[i]);
        pos += c > 0;
        neg += c < 0;
    }
    return pos == 0 || neg == 0;
}
double quad_seg(const Quad &q, V a, V b) {
    if (in_quad(q, a) || in_quad(q, b)) return 0;
    double m = INF;
    for (int i = 0; i < 4; ++i) m = std::min(m, seg_seg(q[i], q[(i + 1) % 4], a, b));
    return m;
}
double quad_line(const Quad &q, const std::vector<V> &l) {
    double m = INF;
    for (size_t i = 0; i + 1 < l.size(); ++i) m = std::min(m, quad_seg(q, l[i], l[i + 1]));
    return m;
}
double quad_point(const Quad &q, V p) {
    if (in_quad(q, p)) return 0;
    double m = INF;
    for (int i = 0; i < 4; ++i) m = std::min(m, pt_seg(p, q[i], q[(i + 1) % 4]));
    return m;
}
bool quads_overlap(const Quad &a, const Quad &b) {   // separating axes; touching is not overlapping
    for (const Quad *q : {&a, &b}) {
        for (int i = 0; i < 2; ++i) {
            const V axis = perp((*q)[i + 1] - (*q)[i]);
            double amin = INF, amax = -INF, bmin = INF, bmax = -INF;
            for (const V &p : a) amin = std::min(amin, dot(p, axis)), amax = std::max(amax, dot(p, axis));
            for (const V &p : b) bmin = std::min(bmin, dot(p, axis)), bmax = std::max(bmax, dot(p, axis));
            if (amax <= bmin + 1e-9 || bmax <= amin + 1e-9) return false;
        }
    }
    return true;
}
// a rectangle: centre, front direction f (unit), frontage w (across f), depth d (along f)
Quad rect(V c, V f, double w, double d) {
    const V s = perp(f) * (w / 2), k = f * (d / 2);
    return {c + k - s, c + k + s, c - k + s, c - k - s};
}

// ---- a fixed PRNG (splitmix64)
struct Rng {
    uint64_t s;
    uint64_t next() {
        uint64_t z = (s += 0x9e3779b97f4a7c15ull);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
        return z ^ (z >> 31);
    }
    double u() { return (double)(next() >> 11) * (1.0 / 9007199254740992.0); }
    double r(double a, double b) { return a + (b - a) * u(); }
};

// ---- the water a site brings
struct Water {
    std::vector<V> river, coast;
    double rw = 0;
    V sea{};   // toward the sea
    bool coast_wet(V p) const {
        if (coast.size() < 2) return false;
        double best = INF;
        size_t bi = 0;
        for (size_t i = 0; i + 1 < coast.size(); ++i) {
            const double dd = pt_seg(p, coast[i], coast[i + 1]);
            if (dd < best) best = dd, bi = i;
        }
        const V ab = coast[bi + 1] - coast[bi];
        const double side = cross(ab, p - coast[bi]), seaside = dot(perp(ab), sea);
        return side != 0 && seaside != 0 && (side > 0) == (seaside > 0);
    }
    // distance to the nearest water's edge, negative in the water
    double clear(V p) const {
        double c = INF;
        if (river.size() >= 2) c = std::min(c, line_dist(river, p) - rw / 2);
        if (coast.size() >= 2) { const double dd = line_dist(coast, p); c = std::min(c, coast_wet(p) ? -dd : dd); }
        return c;
    }
    bool river_wet(V p) const { return river.size() >= 2 && line_dist(river, p) < rw / 2; }
    double quad_clear(const Quad &q) const {
        for (const V &p : q) if (clear(p) < 0) return -1;
        double c = INF;
        if (river.size() >= 2) c = std::min(c, quad_line(q, river) - rw / 2);
        if (coast.size() >= 2) c = std::min(c, quad_line(q, coast));
        return c;
    }
};

constexpr int N = 144;   // samples round a ring
using Radii = std::array<double, N>;
double sample(const Radii &r, double a) {
    double t = a / (2 * PI);
    t = (t - std::floor(t)) * N;
    const int i = std::min(N - 1, (int)t);
    const double f = t - i;
    return r[i] * (1 - f) + r[(i + 1) % N] * f;
}
double sample_ang(int k) { return 2 * PI * k / N; }

// curve: the wall, closed; chord: its joints, a wall's length apart (the last chord may be shorter), closed
struct Ring { LayoutRing def; Radii raw{}, wall{}; std::vector<V> curve, chord; };
constexpr double CLEAR = 8;   // the least distance between two walls (rings, the keep's yard): the owner's rule

enum Kind { SQUARE, MAIN, RING, RADIAL, LANE, QUAY };
struct Line {
    std::vector<V> p;
    std::vector<double> s;   // arc length at each point
    double width = 0;
    Kind kind = LANE;
    int level = 0;   // a ring street: the level it opens at
    std::vector<int> lv;   // the level each segment opens at (Gen::levels)
    double lo_x = 0, lo_z = 0, hi_x = 0, hi_z = 0;   // bounds
    void measure() {
        s.assign(p.size(), 0);
        lo_x = hi_x = p[0].x;
        lo_z = hi_z = p[0].z;
        for (size_t i = 1; i < p.size(); ++i) {
            s[i] = s[i - 1] + len(p[i] - p[i - 1]);
            lo_x = std::min(lo_x, p[i].x), hi_x = std::max(hi_x, p[i].x);
            lo_z = std::min(lo_z, p[i].z), hi_z = std::max(hi_z, p[i].z);
        }
    }
    double length() const { return s.empty() ? 0 : s.back(); }
    int level_at(double d) const {
        size_t i = 1;
        while (i + 1 < p.size() && s[i] < d) ++i;
        return lv.empty() ? 1 : lv[i - 1];
    }
    V at(double d, V &tangent) const {
        size_t i = 1;
        while (i + 1 < p.size() && s[i] < d) ++i;
        const double seg = s[i] - s[i - 1];
        const double t = seg > 0 ? std::clamp((d - s[i - 1]) / seg, 0.0, 1.0) : 0.0;
        tangent = norm(p[i] - p[i - 1]);
        return p[i - 1] + (p[i] - p[i - 1]) * t;
    }
};

struct Lot { GrownPlot g; Quad q, qx; int band = 1, native = 1; bool outside = false; double dist = 0; size_t order = 0; };

struct Gen {
    const TownLayout &L;
    const Site &S;
    Rng rng;
    Water water;
    V c;
    double back = 0;   // math angle of the back
    std::vector<Ring> rings;
    std::vector<Line> lines;   // [0] = the square's edge (not output)
    std::vector<Bridge> bridges;
    std::vector<Lot> lots;
    std::vector<double> gate_angs;
    std::vector<std::string> missing;
    std::vector<DroppedRing> dropped;
    int keep = -1;     // the lot index of the keep (the first `back` baseline), or -1
    Quad keep_q{};     // the keep's plot, or its yard when it has one: what streets keep off
    std::vector<V> yard_line;   // the keep's yard wall: closed, or core wall -> front corners -> core wall (merged)
    bool yard_merged = false;
    int yard_opens = 1;
    double off_in = 0, off_out = 0, off_quay = 0;

    Gen(const TownLayout &l, const Site &s, uint64_t seed) : L(l), S(s), rng{plan_hash(l.id + "#" + std::to_string(seed))} {}

    bool in_bounds(V p, double m) const { return p.x >= m && p.z >= m && p.x <= L.w - m && p.z <= L.d - m; }
    int last_level() const { return rings.back().def.opens_at; }
    // the level a point belongs to (by the raw rings: a wall pressed in by water does not move a ring), and whether
    // it is outside every ring
    int band(V p, bool *outside = nullptr) const {
        const V v = p - c;
        const double r = len(v), a = ang(v);
        for (const Ring &g : rings)
            if (r <= sample(g.raw, a)) { if (outside) *outside = false; return g.def.opens_at; }
        if (outside) *outside = true;
        return last_level();
    }
    double reach(V p) const { const V v = p - c; return len(v) - sample(rings.back().raw, ang(v)); }   // > 0 outside
    bool near_keep(V p, double m) const {
        if (keep < 0) return false;
        return quad_point(keep_q, p) < m;
    }
    bool crosses_wall(V a, V b) const {
        for (const Ring &g : rings) if (g.def.wall && line_crosses(g.curve, a, b)) return true;
        return line_crosses(yard_line, a, b);
    }
    std::array<double, 2> dims(const std::string &size) const {
        const auto &d = size == "small" ? L.small : size == "medium" ? L.medium : L.large;
        return {d[0], d[1]};
    }

    void site_water() {
        for (const Point &p : S.river) water.river.push_back({p[0], p[1]});
        for (const Point &p : S.coast) water.coast.push_back({p[0], p[1]});
        water.rw = S.river_width;
        water.sea = unit(bearing_ang(S.coast_water));
    }

    // the square keeps off the water: moved straight away until the core ring's width of land is between them
    void place_square() {
        c = {L.square_x, L.square_z};
        const double need = rings.front().def.radius * 0.85;
        const double cl = water.clear(c);
        if (cl < need) {
            V away = water.sea * -1;
            if (water.river.size() >= 2 && line_dist(water.river, c) - water.rw / 2 <= cl + 1e-9) {
                away = c - line_near(water.river, c);
                if (len(away) < 1e-6) away = perp(norm(water.river.back() - water.river.front()));
            }
            c = c + norm(away) * (need - cl);
        }
        const double m = std::min({rings.front().def.radius * 0.6, L.w / 2, L.d / 2});
        c = {std::clamp(c.x, m, L.w - m), std::clamp(c.z, m, L.d - m)};
    }

    // rings: a rough, lopsided polygon round the square -- few corners at irregular angles, each side pushed or pulled
    // (irregularity), the whole stretched deep toward the front and shallow at the back (so the square and the keep
    // sit at the back of the core), and past the core one to three districts bulging out as lobes; then the wall's
    // radius, pressed in so it stays inside the plan and off the water (on a coast it leaves room for the quay street)
    void grow_rings() {
        const double wall_margin_coast = off_quay + L.lane_width / 2 + L.wall_thickness / 2 + 2;
        const double wall_margin_river = L.wall_thickness / 2 + 3;
        double keep_reach = 0;   // the core wall must clear the keep at the back
        for (const LayoutBaseline &b : L.baselines) {
            if (b.near != "back") continue;
            const auto dd = dims(b.size);
            const double w = b.w > 0 ? b.w : dd[0], d = b.d > 0 ? b.d : dd[1], f = L.square_r + L.setback + d;
            keep_reach = std::sqrt(f * f + w * w / 4) + L.wall_thickness / 2 + 2;
            break;
        }
        std::vector<double> lobes;   // the districts' bearings: anywhere but the back, and toward dry land in the plan
        const int n_lobes = 1 + (int)(rng.u() * 3);
        for (int k = 0; k < n_lobes; ++k) {
            double a = 0;
            for (int t = 0; t < 8; ++t) {
                a = back + PI + rng.r(-0.8 * PI, 0.8 * PI);
                const V p = c + unit(a) * L.rings.back().radius;
                if (in_bounds(p, 0) && water.clear(p) > 10) break;
            }
            lobes.push_back(a);
        }
        for (const LayoutRing &def : L.rings) {
            Ring g;
            g.def = def;
            const bool core = rings.empty();
            const int nv = (core ? 5 : 7) + (int)(rng.u() * 3);
            // corners out by 1/cos(pi/nv), so the sides between them pass about `radius` out (the ring keeps its area)
            // and the whole ring shifted toward the front, the outer ones further: the square and the keep sit at the back
            // of the core, the core at the back of the town
            const double r0 = L.rings.front().radius, shift = 0.24 * r0 + 0.12 * (def.radius - r0);
            const double a0 = rng.r(0, 2 * PI), corner = 1 / dcos(PI / nv);
            std::vector<V> poly;
            for (int k = 0; k < nv; ++k) {
                const double a = a0 + 2 * PI * (k + rng.r(-0.3, 0.3)) / nv;
                double m = 1 + 1.6 * def.irregularity * rng.r(-1, 1);
                if (!core) {
                    m -= 0.02;
                    for (size_t li = 0; li < lobes.size(); ++li) {
                        const double cs = std::max(0.0, dcos(a - lobes[li]));
                        m += (0.22 + 0.06 * (double)li) * cs * cs * cs;
                    }
                }
                poly.push_back(unit(a) * (def.radius * m * corner - shift * dcos(a - back)));
            }
            for (int i = 0; i < N; ++i) {
                const V u = unit(sample_ang(i));
                double r = def.radius;
                for (int k = 0; k < nv; ++k) {   // the side the ray crosses (the polygon is star-shaped round c)
                    const V P = poly[k], Q = poly[(k + 1) % nv];
                    if (cross(P, u) >= 0 && cross(u, Q) > 0) { r = cross(P, Q - P) / cross(u, Q - P); break; }
                }
                if (core && std::fabs(wrap(sample_ang(i) - back)) < rad(70)) r = std::max(r, keep_reach);
                if (!core) r = std::max(r, rings.back().raw[i] + 12);
                g.raw[i] = r;
            }
            // the plan's edge presses a wall in, leaving room for each walled ring outside it (which may not leave the plan)
            int walls_out = 0;
            for (size_t k = rings.size() + 1; k < L.rings.size(); ++k) walls_out += L.rings[k].wall;
            const double edge = L.wall_thickness + 1 + (def.wall ? walls_out * (CLEAR + 2.5) : 0);
            for (int i = 0; i < N; ++i) {
                const V u = unit(sample_ang(i));
                double r = L.square_r + 4;
                while (r < g.raw[i]) {
                    const V p = c + u * (r + 0.5);
                    if (!in_bounds(p, edge)) break;
                    if (water.coast.size() >= 2 && (water.coast_wet(p) || line_dist(water.coast, p) < wall_margin_coast)) break;
                    if (water.river.size() >= 2 && line_dist(water.river, p) - water.rw / 2 < wall_margin_river) break;
                    r += 0.5;
                }
                g.wall[i] = std::min(r, g.raw[i]);
            }
            // a wall never comes within CLEAR of the walled ring inside it: where water or the plan's edge pressed the two
            // together it is pushed back out (into the water it then ends on; never out of the plan -- a ring that cannot
            // clear is dropped later)
            const Ring *in = nullptr;
            for (const Ring &o : rings) if (o.def.wall) in = &o;
            if (def.wall && in) {
                const double need = CLEAR + 1.5;   // + room for the chords cutting the curve
                // out to radius r on ray i, but never over the water to its far side (it stops in the water) nor out of
                // the plan; true when it moved
                auto push = [&](int i, double r) {
                    const V u = unit(sample_ang(i));
                    if (!in_bounds(c + u * r, L.wall_thickness + 1)) return false;
                    double to = r;
                    if (water.clear(c + u * r) >= 0)
                        for (double x = g.wall[i]; x < r; x += 0.5)
                            if (water.clear(c + u * x) < 0) { to = x; break; }
                    if (to <= g.wall[i] + 1e-9) return false;
                    g.wall[i] = to;
                    return true;
                };
                for (int i = 0; i < N; ++i)   // outside it on every ray, then clear of it every way
                    if (g.wall[i] < in->wall[i] + need) push(i, in->wall[i] + need);
                for (int it = 0; it < 100; ++it) {
                    bool moved = false;
                    for (int i = 0; i < N; ++i) {
                        const double d = line_dist(in->curve, c + unit(sample_ang(i)) * g.wall[i]);
                        if (d < need && push(i, g.wall[i] + need - d + 0.25)) moved = true;
                    }
                    if (!moved) break;
                }
                // pushed out onto the shore's quay strip: on into the sea, so the wall ends on the shore and the quay stays
                if (water.coast.size() >= 2)
                    for (int i = 0; i < N; ++i) {
                        const V u = unit(sample_ang(i));
                        if (water.coast_wet(c + u * g.wall[i]) ||
                            line_dist(water.coast, c + u * g.wall[i]) >= wall_margin_coast)
                            continue;
                        double r = g.wall[i];
                        while (r < g.wall[i] + 60 && in_bounds(c + u * r, L.wall_thickness + 1) && !water.coast_wet(c + u * (r - 2))) r += 0.5;
                        if (water.coast_wet(c + u * (r - 2))) g.wall[i] = r;
                    }
                for (int i = 0; i < N; ++i) g.raw[i] = std::max(g.raw[i], g.wall[i]);
            }
            for (int i = 0; i <= N; ++i) g.curve.push_back(c + unit(sample_ang(i % N)) * g.wall[i % N]);
            rings.push_back(std::move(g));
        }
    }

    void add_line(std::vector<V> pts, double width, Kind kind, int level = 0) {
        if (pts.size() < 2) return;
        Line l;
        l.p = std::move(pts);
        l.width = width;
        l.kind = kind;
        l.level = level;
        l.measure();
        lines.push_back(std::move(l));
    }

    // the keep: the first `back` baseline, fronting the square at the back
    void place_keep() {
        for (size_t i = 0; i < L.baselines.size(); ++i) {
            const LayoutBaseline &b = L.baselines[i];
            if (b.near != "back") continue;
            const auto dd = dims(b.size);
            const double w = b.w > 0 ? b.w : dd[0], d = b.d > 0 ? b.d : dd[1];
            const V dir = unit(back);
            const V ctr = c + dir * (L.square_r + L.setback + d / 2);
            Lot lot;
            lot.q = rect(ctr, dir * -1, w, d);
            for (const V &p : lot.q) if (!in_bounds(p, 1)) return;
            if (water.quad_clear(lot.q) < 1) return;
            lot.qx = rect(ctr, dir * -1, w + L.gap, d + L.gap);
            lot.g = {b.id, b.size, b.baseline, ctr.x, ctr.z, w, d, deg360(back + PI + PI / 2), b.opens_at};
            lot.band = lot.native = band(ctr);
            lot.dist = len(ctr - c);
            lot.order = lots.size();
            keep = (int)lots.size();
            keep_q = lot.q;
            if (b.yard) make_yard(lot);
            lots.push_back(lot);
            return;
        }
    }

    // the keep's yard: its plot's rectangle when that stands CLEAR inside the core wall; else its sides run on back
    // from the front corners to the core wall, and the yard shares that run of it
    void make_yard(const Lot &lot) {
        const Quad &q = lot.q;   // front-left, front-right, back-right, back-left (the front looks at the square)
        yard_opens = lot.g.opens_at;
        const Ring *core = nullptr;
        for (const Ring &g : rings) if (g.def.wall) { core = &g; break; }
        bool clear = true;
        for (int i = 0; core && i < 4 && clear; ++i) {
            const V v = q[i] - c;
            clear = len(v) < sample(core->wall, ang(v));
            for (size_t j = 0; clear && j + 1 < core->chord.size(); ++j)
                clear = seg_seg(q[i], q[(i + 1) % 4], core->chord[j], core->chord[j + 1]) >= CLEAR;
        }
        auto hit = [&](V a, V d, V &at) {   // where the ray a + t d (t > 0) first meets the core wall's chords
            double best = INF;
            for (size_t j = 0; j + 1 < core->chord.size(); ++j) {
                const V p = core->chord[j], e = core->chord[j + 1] - p;
                const double den = cross(d, e);
                if (std::fabs(den) < 1e-12) continue;
                const double t = cross(p - a, e) / den, u = cross(p - a, d) / den;
                if (t > 0 && u >= 0 && u <= 1) best = std::min(best, t);
            }
            at = a + d * best;
            return best < INF;
        };
        V hl, hr;
        if (clear || !hit(q[0], norm(q[3] - q[0]), hl) || !hit(q[1], norm(q[2] - q[1]), hr)) {
            yard_line = {q[0], q[1], q[2], q[3], q[0]};
            return;
        }
        yard_line = {hl, q[0], q[1], hr};
        yard_merged = true;
        keep_q = {q[0], q[1], hr, hl};
    }

    // a main street: from the square toward the plan's edge on a gate's bearing, turning toward it a little each step
    // while a slow random wobble bends it; it steers round the keep and the sea, and bridges a river
    void main_street(double gate_ang) {
        double start_ang = gate_ang;
        if (keep >= 0 && std::fabs(wrap(gate_ang - back)) < rad(40))   // a gate behind the keep: leave the square beside it
            start_ang = back + (wrap(gate_ang - back) >= 0 ? 1 : -1) * rad(50);
        V p = c + unit(start_ang) * (L.square_r * 0.9);
        // the target: where the gate's ray from the square leaves the plan
        const V dir = unit(gate_ang);
        double t = INF;
        if (dir.x > 1e-9) t = std::min(t, (L.w - c.x) / dir.x);
        if (dir.x < -1e-9) t = std::min(t, -c.x / dir.x);
        if (dir.z > 1e-9) t = std::min(t, (L.d - c.z) / dir.z);
        if (dir.z < -1e-9) t = std::min(t, -c.z / dir.z);
        const V target = c + dir * t;
        const double step = 4;
        double h = start_ang, wob = 0;
        std::vector<V> pts{p};
        const double mw = L.main_width / 2 + 1;
        for (int it = 0; it < 400; ++it) {
            const V to = target - p;
            if (len(to) <= step) { pts.push_back(target); break; }
            h += std::clamp(wrap(ang(to) - h), -0.16, 0.16);
            const bool close = len(to) < 3 * step;
            wob = 0.8 * wob + 0.2 * rng.r(-0.7, 0.7);
            double head = h + (close ? 0.2 : 1.0) * wob;
            V q = p + unit(head) * step;
            if (!in_bounds(q, 0)) {
                q = {std::clamp(q.x, 0.0, L.w), std::clamp(q.z, 0.0, L.d)};
                pts.push_back(q);
                break;
            }
            auto blocked = [&](V x) { return near_keep(x, mw) || water.coast_wet(x); };
            if (blocked(q)) {
                bool ok = false;
                for (int k = 1; k <= 6 && !ok; ++k)
                    for (int sgn : {1, -1}) {
                        const double hh = head + sgn * k * 0.26;
                        const V qq = p + unit(hh) * step;
                        if (in_bounds(qq, 0) && !blocked(qq)) { q = qq, h = head = hh, ok = true; break; }
                    }
                if (!ok) break;
            }
            if (water.river_wet(q)) {   // a bridge: straight across (square to the river) until dry land
                const V on = line_near(water.river, q);
                V u{1, 0};
                for (size_t i = 0; i + 1 < water.river.size(); ++i)
                    if (pt_seg(on, water.river[i], water.river[i + 1]) < 1e-6) { u = perp(norm(water.river[i + 1] - water.river[i])); break; }
                if (dot(u, unit(head)) < 0) u = u * -1;
                head = ang(u);
                V b = p;
                int n = 0;
                while (!water.river_wet(b) && n < 20) b = b + u, ++n;   // to the water
                while (water.river_wet(b) && n < 200) b = b + u, ++n;   // across
                b = b + u * 1.5;
                if (!in_bounds(b, 0) || water.river_wet(b)) break;
                bridges.push_back({L.bridge_kit, {p.x, p.z}, {b.x, b.z}, L.main_width, 1});
                pts.push_back(b);
                p = b;
                h = head;
                continue;
            }
            pts.push_back(q);
            p = q;
        }
        add_line(std::move(pts), L.main_width, MAIN);
    }

    // a lane: walks from `start` on `h`, wobbling, until it meets another street (it joins it there), a wall, the
    // water, the square, the keep or the plan's edge, or has gone `max_len`
    void lane(V start, double h, double max_len, size_t parent, Kind kind) {
        std::vector<V> pts{start};
        V p = start;
        double wob = 0, gone = 0;
        const double step = 3;
        while (gone < max_len) {
            wob = 0.7 * wob + 0.3 * rng.r(-0.5, 0.5);
            const V q = p + unit(h + wob) * step;
            if (!in_bounds(q, 2) || water.clear(q) < L.lane_width / 2 + 0.5 || near_keep(q, L.lane_width / 2 + 1) ||
                len(q - c) < L.square_r + L.lane_width / 2 || crosses_wall(p, q))
                break;
            bool joined = false;
            for (size_t j = 0; j < lines.size() && !joined; ++j) {
                if (j == parent || lines[j].kind == SQUARE) continue;
                if (line_dist(lines[j].p, q) < (lines[j].width + L.lane_width) / 2 + 0.5) {
                    pts.push_back(line_near(lines[j].p, q));
                    joined = true;
                }
            }
            if (joined) break;
            pts.push_back(q);
            p = q;
            gone += step;
            h += wob * 0.3;
        }
        if (pts.size() >= 2) {
            double l = 0;
            for (size_t i = 1; i < pts.size(); ++i) l += len(pts[i] - pts[i - 1]);
            if (l >= 8) add_line(std::move(pts), L.lane_width, kind);
        }
    }

    // street fragments along a walled ring at `off` inside (or outside, off < 0) its wall; broken where it cannot run
    void ring_street(const Ring &g, double off, const Ring *next, const Ring *inner) {
        const int level = off > 0 || !next ? g.def.opens_at : next->def.opens_at;
        std::vector<char> ok(N);
        std::vector<V> at(N);
        for (int i = 0; i < N; ++i) {
            const double r = g.wall[i] - off;
            at[i] = c + unit(sample_ang(i)) * r;
            ok[i] = r > L.square_r + L.lane_width + 6 && in_bounds(at[i], 2) && water.clear(at[i]) > L.lane_width / 2 + 1 &&
                    !near_keep(at[i], L.lane_width / 2 + 1) && (!next || r < next->raw[i] - 4) &&
                    (off > 0 || g.wall[i] >= g.raw[i] - 0.01) &&   // outside a wall pressed in by water: no room
                    (!inner || r > inner->wall[i] + off_out);      // nor where water presses two walls together
        }
        // only fragments run along a wall, never a full ring: arcs of 45..100 degrees with gaps of 15..45 between
        // them (outside the core's wall, where the next level's houses grow, longer arcs and shorter gaps)
        for (int i = (int)(rng.u() * N), left = N; left > 0;) {
            const int on = (int)(off > 0 ? rng.r(18, 40) : rng.r(24, 48)), gap = (int)(off > 0 ? rng.r(6, 18) : rng.r(5, 12));
            i += on, left -= on;
            for (int k = 0; k < gap && left > 0; ++k, --left) ok[(i++) % N] = 0;
        }
        int start = 0;
        while (start < N && ok[start]) ++start;
        if (start == N) {   // the whole loop
            std::vector<V> loop(at.begin(), at.end());
            loop.push_back(at[0]);
            add_line(std::move(loop), L.lane_width, RING, level);
            return;
        }
        std::vector<V> run;
        for (int k = 1; k <= N; ++k) {
            const int i = (start + k) % N;
            if (ok[i]) { run.push_back(at[i]); continue; }
            if (run.size() >= 4) add_line(run, L.lane_width, RING, level);
            run.clear();
        }
        if (run.size() >= 4) add_line(run, L.lane_width, RING, level);
    }

    // a quay street along the shore, set back far enough for a row of harbour plots between it and the water
    void quay() {
        if (water.coast.size() < 2) return;
        std::vector<V> run;
        auto flush = [&] {
            if (run.size() >= 6) add_line(run, L.lane_width, QUAY);
            run.clear();
        };
        for (size_t i = 0; i + 1 < water.coast.size(); ++i) {
            const V a = water.coast[i], b = water.coast[i + 1];
            V n = norm(perp(b - a));
            if (dot(n, water.sea) > 0) n = n * -1;   // toward the land
            const double l = len(b - a);
            for (double s = 0; s < l; s += 3) {
                const V q = a + norm(b - a) * s + n * off_quay;
                bool ok = in_bounds(q, 2) && reach(q) < L.spill && !near_keep(q, L.lane_width) &&
                          len(q - c) > L.square_r + 4 && water.clear(q) > off_quay - 2;
                for (const Ring &g : rings)
                    if (ok && g.def.wall && line_dist(g.curve, q) < L.lane_width / 2 + L.wall_thickness / 2 + 1) ok = false;
                if (ok) run.push_back(q);
                else flush();
            }
        }
        flush();
    }

    // the level each street segment opens at: an arriving road at 1; a ring street with its ring; the rest with the
    // ring each segment runs in, never before the segment it grows from (so no piece floats unconnected)
    void levels() {
        for (Line &l : lines) {
            const int first = rings.front().def.opens_at;
            l.lv.assign(l.p.size() - 1, first);
            if (l.kind == SQUARE || l.kind == MAIN) continue;
            int cur = l.kind == RING ? l.level : first;
            for (size_t i = 0; i + 1 < l.p.size(); ++i) {
                if (l.kind != RING) cur = std::max(cur, band((l.p[i] + l.p[i + 1]) * 0.5));
                l.lv[i] = cur;
            }
        }
    }

    // ---- plots
    bool make(const Line &l, double s_mid, int side, double w, double d, Lot &lot) const {
        V t;
        const V p = l.at(s_mid, t);
        const V n = perp(t) * side;
        const V ctr = p + n * (l.width / 2 + L.setback + d / 2);
        const V f = n * -1;   // the front looks at the street
        lot.q = rect(ctr, f, w, d);
        lot.qx = rect(ctr, f, w + L.gap, d + L.gap);
        lot.g.x = ctr.x;
        lot.g.z = ctr.z;
        lot.g.w = w;
        lot.g.d = d;
        lot.g.facing = deg360(ang(f) + PI / 2);
        lot.dist = len(ctr - c);
        lot.band = lot.native = std::max(band(ctr, &lot.outside), l.level_at(s_mid));   // never before its street
        return true;
    }
    bool valid(const Lot &lot, Kind kind) const {
        if (lot.outside && (!(kind == MAIN || kind == QUAY) || reach({lot.g.x, lot.g.z}) > L.spill)) return false;
        for (const V &p : lot.q) if (!in_bounds(p, 1)) return false;
        const double rad_lot = (lot.g.w + lot.g.d + 2 * L.gap) / 2;
        for (const Lot &o : lots) {
            if (std::fabs(o.g.x - lot.g.x) > rad_lot + (o.g.w + o.g.d + 2 * L.gap) / 2 ||
                std::fabs(o.g.z - lot.g.z) > rad_lot + (o.g.w + o.g.d + 2 * L.gap) / 2)
                continue;
            if (quads_overlap(lot.qx, o.qx)) return false;
        }
        if (quad_point(lot.q, c) < L.square_r) return false;
        for (const Line &s : lines) {
            if (s.kind == SQUARE) continue;
            const double m = s.width / 2 + rad_lot + 1;
            if (lot.g.x < s.lo_x - m || lot.g.x > s.hi_x + m || lot.g.z < s.lo_z - m || lot.g.z > s.hi_z + m) continue;
            if (quad_line(lot.q, s.p) < s.width / 2 + 0.2) return false;
        }
        for (const Ring &g : rings)
            if (g.def.wall && quad_line(lot.q, g.curve) < L.wall_thickness / 2 + 0.5) return false;
        if (quad_line(lot.q, yard_line) < L.wall_thickness / 2 + 0.5) return false;
        if (water.quad_clear(lot.q) < 1) return false;
        return true;
    }

    void place_baselines() {
        V gate_pt = c;   // the main gate: the one nearest the front, where it meets the core ring
        double best = INF;
        for (double a : gate_angs) {
            const double off = std::fabs(wrap(a - (back + PI)));
            if (off < best) best = off, gate_pt = c + unit(a) * sample(rings.front().wall, a);
        }
        const V back_pt = c + unit(back) * sample(rings.front().wall, back);
        bool keep_done = false;
        for (const LayoutBaseline &b : L.baselines) {
            if (b.near == "back" && !keep_done && keep >= 0) { keep_done = true; continue; }
            const auto dd = dims(b.size);
            const double w = b.w > 0 ? b.w : dd[0], d = b.d > 0 ? b.d : dd[1];
            Lot best_lot;
            double best_score = INF;
            // its own level's streets first; when none has room, a later ring's (it then opens with that ring), then
            // the roads outside the town
            for (int pass = 0; pass < 3 && best_score == INF; ++pass)
            for (const Line &l : lines) {
                if (l.kind == QUAY) continue;
                for (int side : {1, -1})
                    for (double s = w / 2; s <= l.length() - w / 2; s += 1.5) {
                        Lot lot;
                        make(l, s, side, w, d, lot);
                        if ((pass < 2 && lot.outside) || (pass == 0 && lot.native > b.opens_at) || !valid(lot, l.kind)) continue;
                        const V at{lot.g.x, lot.g.z};
                        const V ref = b.near == "gate" ? gate_pt : b.near == "back" ? back_pt : c;
                        const double score = len(at - ref) + rng.r(0, 3);
                        if (score < best_score) best_score = score, best_lot = lot;
                    }
            }
            if (best_score == INF) { missing.push_back(b.id); continue; }   // no room: left out, and said so
            best_lot.g.id = b.id;
            best_lot.g.size = b.size;
            best_lot.g.baseline = b.baseline;
            best_lot.g.opens_at = std::max(b.opens_at, best_lot.native);
            best_lot.order = lots.size();
            lots.push_back(best_lot);
        }
    }

    void place_free() {
        const double total = L.mix[0] + L.mix[1] + L.mix[2];
        for (const Line &l : lines) {
            for (int side : {1, -1}) {
                double s = rng.r(0, 2);
                while (s < l.length() - 2) {
                    const double u = rng.u() * total;
                    std::string size = u < L.mix[0] ? "small" : u < L.mix[0] + L.mix[1] ? "medium" : "large";
                    bool placed = false;
                    for (int attempt = 0; attempt < 3 && !placed; ++attempt) {   // the drawn size, small, a shallow small
                        const auto dd = dims(size);
                        const double w = dd[0] * rng.r(0.85, 1.15), d = dd[1] * (attempt == 2 ? 0.7 : rng.r(0.8, 1.35));   // blocks of uneven depth
                        if (s + w > l.length()) break;
                        Lot lot;
                        make(l, s + w / 2, side, w, d, lot);
                        if (valid(lot, l.kind)) {
                            lot.g.size = size;
                            V t;
                            l.at(s + w / 2, t);
                            if (l.kind == QUAY && dot(perp(t) * side, water.sea) > 0) lot.g.baseline = "harbour";
                            lot.order = lots.size();
                            lots.push_back(lot);
                            s += w + L.gap;
                            placed = true;
                        }
                        size = "small";
                    }
                    if (!placed) s += 1.5;
                }
            }
        }
    }

    // each level keeps at most its `free_max` free plots: its own first, nearest the square first; the rest move to
    // the next level (the town fills in as it grows); what the last level cannot take is dropped
    void cap_levels() {
        std::vector<size_t> carry;
        for (size_t ri = 0; ri < rings.size(); ++ri) {
            const LayoutRing &def = rings[ri].def;
            std::vector<size_t> pool;
            for (size_t i = 0; i < lots.size(); ++i)
                if (lots[i].g.baseline.empty() && lots[i].native == def.opens_at) pool.push_back(i);
            std::stable_sort(pool.begin(), pool.end(), [&](size_t a, size_t b) { return lots[a].dist < lots[b].dist; });
            std::stable_sort(carry.begin(), carry.end(), [&](size_t a, size_t b) { return lots[a].dist < lots[b].dist; });
            pool.insert(pool.end(), carry.begin(), carry.end());
            carry.clear();
            const size_t cap = def.free_max > 0 ? (size_t)def.free_max : pool.size();
            for (size_t k = 0; k < pool.size(); ++k) {
                if (k < cap) lots[pool[k]].g.opens_at = def.opens_at;
                else carry.push_back(pool[k]);
            }
        }
        std::vector<char> drop(lots.size(), 0);
        for (size_t i : carry) drop[i] = 1;
        std::vector<Lot> kept;
        for (size_t i = 0; i < lots.size(); ++i) if (!drop[i]) kept.push_back(lots[i]);
        lots = std::move(kept);
        for (Lot &l : lots) if (l.g.baseline == "harbour") l.g.opens_at = l.native;
    }

    // a walled ring's joints: chords of the wall's length walked round the curve, closed on its start (the last chord
    // may be short); then the owner's rule -- a ring is one closed loop, broken only by gates and the water (a chord
    // whose middle is wet is left out, so both ends of that break are on the water), at least CLEAR from the walled
    // ring inside it. A ring that cannot keep it (it would leave the plan, or meet the ring inside) is dropped whole,
    // and said so: never a fragment ending in open ground
    void ring_walls() {
        const double Lw = L.wall_length;
        std::vector<const Ring *> kept;
        for (Ring &g : rings) {
            if (!g.def.wall) continue;
            const std::vector<V> &W = g.curve;   // closed: W.back() == W.front()
            std::vector<V> &chord = g.chord;
            chord = {W[0]};
            size_t i = 0;
            V a = W[0];
            while (i + 1 < W.size()) {
                const V P = W[i], Q = W[i + 1];
                if (len(Q - a) < Lw) { ++i; continue; }
                const V D = Q - P, PA = P - a;
                const double qa = dot(D, D), qb = 2 * dot(PA, D), qc = dot(PA, PA) - Lw * Lw;
                const double t = (-qb + std::sqrt(std::max(0.0, qb * qb - 4 * qa * qc))) / (2 * qa);
                a = P + D * std::clamp(t, 0.0, 1.0);
                chord.push_back(a);
            }
            if (len(W[0] - chord.back()) > 1e-6) chord.push_back(W[0]);
            std::string why;
            auto wet = [&](const std::vector<V> &ch, size_t k) { return water.clear((ch[k] + ch[k + 1]) * 0.5) < 0; };
            for (size_t k = 0; k + 1 < chord.size() && why.empty(); ++k) {
                if (wet(chord, k)) continue;   // left out (walls)
                if (!in_bounds(chord[k], 0) || !in_bounds(chord[k + 1], 0)) why = "it would leave the plan";
                else
                    for (const Ring *inner : kept)
                        for (size_t j = 0; j + 1 < inner->chord.size() && why.empty(); ++j)
                            if (!wet(inner->chord, j) && seg_seg(chord[k], chord[k + 1], inner->chord[j], inner->chord[j + 1]) < CLEAR)
                                why = "it would come within " + std::to_string((int)CLEAR) + " m of ring " +
                                      std::to_string(inner->def.opens_at) + "'s wall";
            }
            if (!why.empty()) {
                dropped.push_back({g.def.opens_at, why});
                g.def.wall = false;
                chord.clear();
                continue;
            }
            kept.push_back(&g);
        }
    }

    // walls: a piece on each chord (the short last one laid back to end on the ring's start); a chord a main street
    // crosses is a gate (or a gap when the layout has no gate kit); towers at the start, at turns, beside gates and
    // every `tower_every` metres
    void walls(GrownTown &out) const {
        const double Lw = L.wall_length;
        for (const Ring &g : rings) {
            if (!g.def.wall) continue;
            const std::vector<V> &chord = g.chord;
            double since = INF, prev_dir = 0;
            bool prev_gate = false;
            for (size_t k = 0; k + 1 < chord.size(); ++k) {
                V p = chord[k];
                const V q = chord[k + 1], mid = (p + q) * 0.5;
                if (water.clear(mid) < 0) {   // none in the water
                    since = INF;
                    prev_gate = false;
                    continue;
                }
                if (len(q - p) < Lw - 1e-9)   // the short closing chord: its piece starts a wall's length back on the chords
                    for (size_t j = k; j-- > 0;) {
                        if (len(chord[j] - q) < Lw) continue;
                        const V P = chord[j + 1], D = chord[j] - P, PQ = P - q;   // the circle round q meets P -> chord[j]
                        const double qa = dot(D, D), qb = 2 * dot(PQ, D), qc = dot(PQ, PQ) - Lw * Lw;
                        p = P + D * std::clamp((-qb + std::sqrt(std::max(0.0, qb * qb - 4 * qa * qc))) / (2 * qa), 0.0, 1.0);
                        break;
                    }
                bool gate = false;
                for (const Line &s : lines)
                    if (s.kind == MAIN && line_crosses(s.p, p, q)) gate = true;
                const double dir = datan2(-(q.z - p.z), q.x - p.x);
                const double rot = deg360(dir);
                const bool turn = k > 0 && std::fabs(wrap(dir - prev_dir)) > rad(22);
                if (!L.tower_kit.empty() && (since >= L.tower_every || turn || gate || prev_gate)) {
                    out.walls.push_back({L.tower_kit, p.x, p.z, rot, g.def.opens_at});
                    since = 0;
                }
                if (gate) { if (!L.gate_kit.empty()) out.walls.push_back({L.gate_kit, p.x, p.z, rot, g.def.opens_at}); }
                else out.walls.push_back({L.wall_kit, p.x, p.z, rot, g.def.opens_at});
                since += len(q - p);
                prev_dir = dir;
                prev_gate = gate;
            }
        }
    }

    // the yard: pieces a wall's length apart along each side (the last laid back to end on the corner), towers at the
    // corners, the front's middle piece a gate (or an opening) onto the square
    void yard_walls(GrownTown &out) const {
        if (yard_line.size() < 2) return;
        const double Lw = L.wall_length;
        const size_t f = yard_merged ? 1 : 0;   // the front: yard_line[f] -> [f + 1]
        const V front = (yard_line[f] + yard_line[f + 1]) * 0.5;
        size_t gate = SIZE_MAX;
        double gate_d = INF;
        for (size_t e = 0; e + 1 < yard_line.size(); ++e) {
            const V a = yard_line[e], b = yard_line[e + 1], dir = norm(b - a);
            const double l = len(b - a), rot = deg360(datan2(-dir.z, dir.x));
            if (!L.tower_kit.empty()) out.yard.push_back({L.tower_kit, a.x, a.z, rot, yard_opens});
            for (int k = 0; k * Lw < l - 1e-6; ++k) {
                const V p = a + dir * std::max(0.0, std::min(k * Lw, l - Lw));
                if (e == f && len(p + dir * (Lw / 2) - front) < gate_d) gate_d = len(p + dir * (Lw / 2) - front), gate = out.yard.size();
                out.yard.push_back({L.wall_kit, p.x, p.z, rot, yard_opens});
            }
        }
        if (yard_merged && !L.tower_kit.empty()) out.yard.push_back({L.tower_kit, yard_line.back().x, yard_line.back().z, 0, yard_opens});
        if (gate == SIZE_MAX) return;
        if (L.gate_kit.empty()) out.yard.erase(out.yard.begin() + (long)gate);
        else out.yard[gate].kit = L.gate_kit;
    }

    GrownTown run() {
        site_water();
        off_in = L.wall_thickness / 2 + L.setback + L.medium[1] + L.lane_width / 2 + 1.5;
        off_out = off_in;
        off_quay = L.setback + L.medium[1] + L.lane_width / 2 + 1.5;
        rings.clear();
        // the rings need the square, and the square needs the core ring's radius: place it from the layout first
        c = {L.square_x, L.square_z};
        rings.push_back(Ring{L.rings.front(), {}, {}, {}});
        place_square();
        rings.clear();
        back = bearing_ang(S.has_rise ? S.rise : L.back);
        grow_rings();
        ring_walls();
        {   // the square's edge: plots front onto it
            std::vector<V> sq;
            for (int i = 0; i <= 48; ++i) sq.push_back(c + unit(2 * PI * i / 48) * L.square_r);
            add_line(std::move(sq), 0, SQUARE);
        }
        place_keep();
        // gates: one per arriving road (else the layout's), none closer than 35 degrees to another
        for (double b : (S.roads.empty() ? L.gates : S.roads)) {
            const double a = bearing_ang(b);
            bool dup = false;
            for (double o : gate_angs) dup = dup || std::fabs(wrap(a - o)) < rad(35);
            if (!dup) gate_angs.push_back(a);
        }
        for (double a : gate_angs) main_street(a);
        // ring streets inside each wall, and outside the core's wall when the town grows past it
        const Ring *outer_wall = nullptr;
        size_t outside_core = SIZE_MAX;
        const Ring *inner = nullptr;
        for (size_t i = 0; i < rings.size(); ++i) {
            if (!rings[i].def.wall) continue;
            ring_street(rings[i], off_in, nullptr, inner);
            if (i == 0 && rings.size() > 1) {
                const size_t before = lines.size();
                ring_street(rings[i], -off_out, &rings[1], nullptr);
                if (lines.size() > before) outside_core = before;
            }
            if (i > 0) outer_wall = &rings[i];
            inner = &rings[i];
        }
        // radials: from the street outside the core's wall out to the next wall (or the last ring)
        const double r0 = rings.front().def.radius, r1 = rings.back().def.radius;
        if (rings.size() > 1) {
            const int n = std::max(0, (int)std::lround(L.density * 2 * PI * (r0 + r1) / 2 / 55));
            const double base = rng.r(0, 2 * PI);
            for (int k = 0; k < n; ++k) {
                const double a = base + 2 * PI * (k + rng.r(-0.3, 0.3)) / n;
                bool near_gate = false;
                for (double g : gate_angs) near_gate = near_gate || std::fabs(wrap(a - g)) < rad(20);
                if (near_gate) continue;
                const V start = c + unit(a) * (sample(rings.front().wall, a) + off_out);
                if (!in_bounds(start, 2) || water.clear(start) < L.lane_width || near_keep(start, L.lane_width)) continue;
                const double far = (outer_wall ? sample(outer_wall->wall, a) : sample(rings.back().raw, a)) -
                                   len(start - c) + 4;
                lane(start, a, far, outside_core, RADIAL);
            }
        }
        // forks off the main streets, radials and wall fragments at irregular angles, then forks off those forks;
        // a fork that meets nothing within its length is a dead end
        for (size_t from = 1, to = lines.size(), gen = 0; gen < 2; ++gen, from = to, to = lines.size())
        for (size_t i = from; i < to; ++i) {
            if (lines[i].kind == QUAY || lines[i].kind == SQUARE) continue;
            const double l = lines[i].length();
            for (double s = 14; s < l - 8; s += rng.r(12, 22) / std::max(0.1, L.density)) {
                if (rng.u() > (gen == 0 ? 0.75 : 0.35)) continue;
                V t;
                const V p = lines[i].at(s, t);
                bool outside = false;
                band(p, &outside);
                if (outside) continue;
                const int side = rng.u() < 0.5 ? 1 : -1;
                lane(p + perp(t) * (side * lines[i].width / 2), ang(t) + side * rng.r(0.7, 1.9), rng.r(12, 36), i, LANE);
            }
        }
        quay();
        levels();
        place_baselines();
        place_free();
        cap_levels();

        GrownTown out;
        out.id = L.id;
        out.w = L.w;
        out.d = L.d;
        out.square_x = c.x;
        out.square_z = c.z;
        out.square_r = L.square_r;
        walls(out);
        yard_walls(out);
        out.yard_merged = yard_merged;
        for (const Line &l : lines) {   // split where a street's level changes: each piece opens with its level
            if (l.kind == SQUARE) continue;
            Street cur{L.street_kit, {{l.p[0].x, l.p[0].z}}, l.width, l.lv[0]};
            for (size_t i = 1; i < l.p.size(); ++i) {
                if (l.lv[i - 1] != cur.opens_at) {
                    const auto last = cur.points.back();
                    out.streets.push_back(cur);
                    cur.points = {last};
                    cur.opens_at = l.lv[i - 1];
                }
                cur.points.push_back({l.p[i].x, l.p[i].z});
            }
            out.streets.push_back(std::move(cur));
        }
        out.bridges = bridges;
        out.missing = missing;
        out.dropped_rings = dropped;
        // baselines in layout order, then the rest by level and distance from the square
        std::vector<const Lot *> base, rest;
        for (const Lot &l : lots) {
            const bool named = !l.g.baseline.empty() && l.g.baseline != "harbour";
            (named ? base : rest).push_back(&l);
        }
        std::stable_sort(base.begin(), base.end(), [&](const Lot *a, const Lot *b) {
            auto idx = [&](const Lot *x) {
                for (size_t i = 0; i < L.baselines.size(); ++i) if (L.baselines[i].id == x->g.id) return i;
                return L.baselines.size();
            };
            return idx(a) < idx(b);
        });
        std::stable_sort(rest.begin(), rest.end(), [](const Lot *a, const Lot *b) {
            return a->g.opens_at != b->g.opens_at ? a->g.opens_at < b->g.opens_at : a->dist < b->dist;
        });
        for (const Lot *l : base) out.plots.push_back(l->g);
        int n_lot = 0, n_harbour = 0;
        for (const Lot *l : rest) {
            GrownPlot g = l->g;
            g.id = g.baseline == "harbour" ? "harbour_" + std::to_string(++n_harbour) : "lot_" + std::to_string(++n_lot);
            out.plots.push_back(std::move(g));
        }
        return out;
    }
};

bool points(const json &v, std::vector<Point> &out) {
    if (!v.is_array() || v.size() < 2) return false;
    for (const json &p : v) {
        if (!p.is_array() || p.size() != 2 || !p[0].is_number() || !p[1].is_number()) return false;
        out.push_back({p[0].get<double>(), p[1].get<double>()});
    }
    return true;
}

double mm(double v) { const double r = std::floor(v * 1000 + 0.5) / 1000; return r == 0 ? 0 : r; }   // no -0
json pt(const Point &p) { return json::array({mm(p[0]), mm(p[1])}); }
} // namespace

std::array<Point, 4> GrownPlot::corners() const {
    const Quad q = rect({x, z}, unit(bearing_ang(facing)), w, d);
    return {Point{q[0].x, q[0].z}, Point{q[1].x, q[1].z}, Point{q[2].x, q[2].z}, Point{q[3].x, q[3].z}};
}

Result<Site> parse_site(const json &def) {
    using R = Result<Site>;
    Site s;
    if (!def.is_object()) return R::fail("site: not an object");
    if (def.contains("roads")) {
        if (!def["roads"].is_array()) return R::fail("site: roads: must be an array of bearings");
        for (const json &b : def["roads"]) {
            if (!b.is_number()) return R::fail("site: roads: must be an array of bearings");
            s.roads.push_back(b);
        }
    }
    if (def.contains("river")) {
        const json &v = def["river"];
        if (!v.is_object() || !v.contains("points") || !points(v["points"], s.river))
            return R::fail("site: river.points: must be at least two [x, z] points");
        if (!v.contains("width") || !v["width"].is_number() || v["width"] <= 0)
            return R::fail("site: river.width: must be a positive number");
        s.river_width = v["width"];
    }
    if (def.contains("coast")) {
        const json &v = def["coast"];
        if (!v.is_object() || !v.contains("points") || !points(v["points"], s.coast))
            return R::fail("site: coast.points: must be at least two [x, z] points");
        if (!v.contains("water") || !v["water"].is_number()) return R::fail("site: coast.water: must be a bearing");
        s.coast_water = v["water"];
    }
    if (def.contains("rise")) {
        if (!def["rise"].is_number()) return R::fail("site: rise: must be a bearing");
        s.has_rise = true;
        s.rise = def["rise"];
    }
    return R::ok(std::move(s));
}

GrownTown grow_town(const TownLayout &layout, const Site &site, uint64_t seed) { return Gen(layout, site, seed).run(); }

json town_json(const GrownTown &t) {
    json j = {{"id", t.id}, {"size", json::array({mm(t.w), mm(t.d)})},
              {"square", {{"x", mm(t.square_x)}, {"z", mm(t.square_z)}, {"radius", mm(t.square_r)}}},
              {"walls", json::array()}, {"streets", json::array()}, {"bridges", json::array()}, {"plots", json::array()}};
    for (const PlacedKit &w : t.walls)
        j["walls"].push_back({{"kit", w.kit}, {"x", mm(w.x)}, {"z", mm(w.z)}, {"rotation", mm(w.rotation)}, {"opens_at", w.opens_at}});
    if (!t.yard.empty()) {
        j["yard"] = {{"merged", t.yard_merged}, {"walls", json::array()}};
        for (const PlacedKit &w : t.yard)
            j["yard"]["walls"].push_back({{"kit", w.kit}, {"x", mm(w.x)}, {"z", mm(w.z)}, {"rotation", mm(w.rotation)}, {"opens_at", w.opens_at}});
    }
    for (const Street &s : t.streets) {
        json pts = json::array();
        for (const Point &p : s.points) pts.push_back(pt(p));
        json e = {{"points", pts}, {"width", mm(s.width)}, {"opens_at", s.opens_at}};
        if (!s.kit.empty()) e["kit"] = s.kit;
        j["streets"].push_back(e);
    }
    for (const Bridge &b : t.bridges) {
        json e = {{"a", pt(b.a)}, {"b", pt(b.b)}, {"width", mm(b.width)}, {"opens_at", b.opens_at}};
        if (!b.kit.empty()) e["kit"] = b.kit;
        j["bridges"].push_back(e);
    }
    for (const GrownPlot &p : t.plots) {
        json e = {{"id", p.id}, {"x", mm(p.x)}, {"z", mm(p.z)}, {"w", mm(p.w)}, {"d", mm(p.d)}, {"facing", mm(p.facing)},
                  {"size", p.size}, {"opens_at", p.opens_at}};
        if (!p.baseline.empty()) e["baseline"] = p.baseline;
        j["plots"].push_back(e);
    }
    if (!t.missing.empty()) j["missing"] = t.missing;
    for (const DroppedRing &r : t.dropped_rings) j["dropped_rings"].push_back({{"opens_at", r.opens_at}, {"reason", r.reason}});
    return j;
}

} // namespace kitbash
