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

struct Ring { LayoutRing def; Radii raw{}, wall{}; std::vector<V> curve; };   // curve: the wall, closed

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
    int keep = -1;     // the lot index of the keep (the first `back` baseline), or -1
    Quad keep_q{};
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
        return false;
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

    // rings: a radius that wanders (four sine harmonics with random phases), and the wall's radius, pressed in so it
    // stays inside the plan and off the water (on a coast it leaves room for the quay street)
    void grow_rings() {
        const double wall_margin_coast = off_quay + L.lane_width / 2 + L.wall_thickness / 2 + 2;
        const double wall_margin_river = L.wall_thickness / 2 + 3;
        for (const LayoutRing &def : L.rings) {
            Ring g;
            g.def = def;
            double amp[6], ph[6], total = 0;
            for (int k = 2; k <= 5; ++k) amp[k] = rng.r(0.5, 1.0) / k, ph[k] = rng.r(0, 2 * PI), total += amp[k];
            for (int i = 0; i < N; ++i) {
                double n = 0;
                for (int k = 2; k <= 5; ++k) n += amp[k] * dsin(k * sample_ang(i) + ph[k]);
                g.raw[i] = def.radius * (1 + def.irregularity * n / total);
                if (!rings.empty()) g.raw[i] = std::max(g.raw[i], rings.back().raw[i] + 8);
            }
            for (int i = 0; i < N; ++i) {
                const V u = unit(sample_ang(i));
                double r = L.square_r + 4;
                while (r < g.raw[i]) {
                    const V p = c + u * (r + 0.5);
                    if (!in_bounds(p, L.wall_thickness + 1)) break;
                    if (water.coast.size() >= 2 && (water.coast_wet(p) || line_dist(water.coast, p) < wall_margin_coast)) break;
                    if (water.river.size() >= 2 && line_dist(water.river, p) - water.rw / 2 < wall_margin_river) break;
                    r += 0.5;
                }
                g.wall[i] = std::min(r, g.raw[i]);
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
            lots.push_back(lot);
            return;
        }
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

    // a street round a walled ring at `off` inside (or outside, off < 0) its wall; broken where it cannot run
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
                    for (int attempt = 0; attempt < 2 && !placed; ++attempt) {
                        const auto dd = dims(size);
                        const double w = dd[0] * rng.r(0.9, 1.1), d = dd[1] * rng.r(0.9, 1.1);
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

    // walls: chords of the wall's length walked round the curve; a chord a main street crosses is a gate (or a gap
    // when the layout has no gate kit); towers at the start, at turns, beside gates and every `tower_every` metres
    void walls(GrownTown &out) const {
        const double Lw = L.wall_length;
        const Ring *inner = nullptr;
        for (const Ring &g : rings) {
            if (!g.def.wall) continue;
            const Ring *in = inner;
            inner = &g;
            const std::vector<V> &W = g.curve;   // closed: W.back() == W.front()
            std::vector<V> chord{W[0]};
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
            if (len(W[0] - chord.back()) > Lw * 0.4) chord.push_back(W[0]);
            double since = INF, prev_dir = 0;
            bool prev_gate = false;
            for (size_t k = 0; k + 1 < chord.size(); ++k) {
                const V p = chord[k], q = chord[k + 1], mid = (p + q) * 0.5;
                // none in the water, and none where water pressed this wall against the one inside it (that one serves)
                if (water.clear(mid) < 0 || !in_bounds(mid, 0) ||
                    (in && line_dist(in->curve, mid) < L.wall_thickness + 12)) {
                    since = INF;
                    prev_gate = false;
                    continue;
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
        // forks off the main streets and radials
        const size_t forks_from = lines.size();
        for (size_t i = 1; i < forks_from; ++i) {
            if (lines[i].kind != MAIN && lines[i].kind != RADIAL) continue;
            const double l = lines[i].length();
            for (double s = 14; s < l - 8; s += rng.r(16, 26) / std::max(0.1, L.density)) {
                if (rng.u() > 0.55) continue;
                V t;
                const V p = lines[i].at(s, t);
                bool outside = false;
                band(p, &outside);
                if (outside) continue;
                const int side = rng.u() < 0.5 ? 1 : -1;
                lane(p + perp(t) * (side * lines[i].width / 2), ang(t) + side * rng.r(1.0, 1.5), rng.r(10, 28), i, LANE);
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

// ---- parsing
struct Reader {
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
    Reader r;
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
            for (const LayoutBaseline &o : t.baselines)
                if (o.id == b.id) { r.fail(p + "id", "duplicate id " + b.id); return bad(); }
            t.baselines.push_back(b);
        }
    }
    return R::ok(std::move(t));
}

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

Result<TownLayout> parse_town_layout(const json &def, const Catalog &catalog) {
    try { return parse_layout(def, catalog); }
    catch (const std::exception &e) { return Result<TownLayout>::fail(std::string("town layout: ") + e.what()); }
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
    return j;
}

} // namespace kitbash
