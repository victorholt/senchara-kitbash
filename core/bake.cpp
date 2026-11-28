#include "core/bake.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace kitbash {
namespace {
struct V3 { float x, y, z; };
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float axis(V3 v, int a) { return a == 0 ? v.x : (a == 1 ? v.y : v.z); }

struct Tri { V3 a, e1, e2, n; };   // n: the geometric normal (counter-clockwise = outward)
struct Node { V3 lo, hi; int left = -1, first = 0, count = 0; };   // leaf when count > 0; right child = left + 1

struct Bvh {
    std::vector<Tri> tris;
    std::vector<Node> nodes;

    void build() {
        nodes.reserve(tris.size() * 2 + 1);
        nodes.push_back({});
        split(0, 0, int(tris.size()));
    }
    void bounds(Node &nd, int first, int count) const {
        nd.lo = {INFINITY, INFINITY, INFINITY};
        nd.hi = {-INFINITY, -INFINITY, -INFINITY};
        for (int i = first; i < first + count; ++i) {
            const Tri &t = tris[size_t(i)];
            for (V3 p : {t.a, t.a + t.e1, t.a + t.e2}) {
                nd.lo = {std::min(nd.lo.x, p.x), std::min(nd.lo.y, p.y), std::min(nd.lo.z, p.z)};
                nd.hi = {std::max(nd.hi.x, p.x), std::max(nd.hi.y, p.y), std::max(nd.hi.z, p.z)};
            }
        }
    }
    void split(int at, int first, int count) {
        bounds(nodes[size_t(at)], first, count);
        if (count <= 4) { nodes[size_t(at)].first = first; nodes[size_t(at)].count = count; return; }
        const V3 ext = nodes[size_t(at)].hi - nodes[size_t(at)].lo;
        const int ax = ext.x >= ext.y && ext.x >= ext.z ? 0 : (ext.y >= ext.z ? 1 : 2);
        const int mid = first + count / 2;
        auto centre = [ax](const Tri &t) { return 3 * axis(t.a, ax) + axis(t.e1, ax) + axis(t.e2, ax); };
        std::nth_element(tris.begin() + first, tris.begin() + mid, tris.begin() + first + count,
                         [&](const Tri &p, const Tri &q) { return centre(p) < centre(q); });
        const int left = int(nodes.size());
        nodes[size_t(at)].left = left;
        nodes.push_back({});
        nodes.push_back({});
        split(left, first, mid - first);
        split(left + 1, mid, first + count - mid);
    }
    static bool box_hit(const Node &nd, V3 o, V3 inv, float tmax) {
        float t0 = 0, t1 = tmax;
        for (int a = 0; a < 3; ++a) {
            float n = (axis(nd.lo, a) - axis(o, a)) * axis(inv, a), f = (axis(nd.hi, a) - axis(o, a)) * axis(inv, a);
            if (n > f) std::swap(n, f);
            t0 = std::max(t0, n);
            t1 = std::min(t1, f);
            if (t0 > t1) return false;
        }
        return true;
    }
    // The nearest hit, either face: kit parts overlap (a board sunk into a post), and a ray that starts inside a part
    // is blocked by it. A vertex lying ON another part's face (a floor corner at a wall's foot) is blocked by it only
    // where the ray enters that face's front, not where it leaves it.
    float nearest(V3 o, V3 d) const {
        const V3 inv = {1.0f / d.x, 1.0f / d.y, 1.0f / d.z};
        float best = INFINITY;
        int stack[64], sp = 0;
        stack[sp++] = 0;
        while (sp) {
            const Node &nd = nodes[size_t(stack[--sp])];
            if (!box_hit(nd, o, inv, best)) continue;
            if (nd.count == 0) {
                if (sp < 62) { stack[sp++] = nd.left; stack[sp++] = nd.left + 1; }
                continue;
            }
            for (int i = nd.first; i < nd.first + nd.count; ++i) {
                const Tri &t = tris[size_t(i)];
                const V3 p = cross(d, t.e2);
                const float det = dot(t.e1, p);
                if (std::fabs(det) < 1e-12f) continue;
                const float id = 1.0f / det;
                const V3 s = o - t.a;
                const float u = dot(s, p) * id;
                if (u < 0 || u > 1) continue;
                const V3 q = cross(s, t.e1);
                const float v = dot(d, q) * id;
                if (v < 0 || u + v > 1) continue;
                const float tt = dot(t.e2, q) * id;
                if (tt > -1e-4f && tt < best && (tt > 1e-4f || dot(d, t.n) < 0)) best = std::max(tt, 0.0f);
            }
        }
        return best;
    }
};

// A fixed set of unit vectors, the same bits everywhere: points of an LCG in [-1,1]^3 kept inside the unit ball,
// normalised (sqrt is correctly rounded; no libm trig, whose last bit differs between platforms -- docs/LESSONS.md).
std::vector<V3> ray_set(int n) {   // per call, not a static: two Builders may bake on two threads
    std::vector<V3> dirs;
    uint32_t s = 0x9E3779B9u;
    auto next = [&s] { s = s * 1664525u + 1013904223u; return float(s >> 8) / float(1u << 24) * 2.0f - 1.0f; };
    while (int(dirs.size()) < n) {
        const V3 p = {next(), next(), next()};
        const float l2 = dot(p, p);
        if (l2 < 0.04f || l2 > 1.0f) continue;
        dirs.push_back(p * (1.0f / std::sqrt(l2)));
    }
    return dirs;
}

bool near(float a, float b) { return std::fabs(a - b) < 2e-3f; }
} // namespace

void bake_shading(MeshData &mesh, const BakeOptions &opts) {
    Bvh bvh;
    V3 lo = {INFINITY, INFINITY, INFINITY}, hi = {-INFINITY, -INFINITY, -INFINITY};
    for (const auto &s : mesh.surfaces) {
        for (size_t i = 0; i + 2 < s.positions.size(); i += 3) {
            lo = {std::min(lo.x, s.positions[i]), std::min(lo.y, s.positions[i + 1]), std::min(lo.z, s.positions[i + 2])};
            hi = {std::max(hi.x, s.positions[i]), std::max(hi.y, s.positions[i + 1]), std::max(hi.z, s.positions[i + 2])};
        }
    }
    std::vector<V3> offsets = {{0, 0, 0}};
    if (opts.period_x > 0) offsets.insert(offsets.end(), {{opts.period_x, 0, 0}, {-opts.period_x, 0, 0}});
    if (opts.period_z > 0) offsets.insert(offsets.end(), {{0, 0, opts.period_z}, {0, 0, -opts.period_z}});
    for (const auto &s : mesh.surfaces) {
        if (opts.see_through.count(s.material)) continue;
        for (size_t i = 0; i + 2 < s.indices.size(); i += 3) {
            V3 p[3];
            for (int k = 0; k < 3; ++k) {
                const size_t v = size_t(s.indices[i + size_t(k)]) * 3;
                p[k] = {s.positions[v], s.positions[v + 1], s.positions[v + 2]};
            }
            const V3 e1 = p[1] - p[0], e2 = p[2] - p[0], n = cross(e1, e2);
            if (dot(n, n) < 1e-14f) continue;
            for (V3 off : offsets) bvh.tris.push_back({p[0] + off, e1, e2, n});
        }
    }
    if (!bvh.tris.empty()) bvh.build();

    const float diag = std::sqrt(dot(hi - lo, hi - lo));
    const float len = opts.length > 0 ? opts.length : std::clamp(0.1f * diag, 0.25f, 1.5f);
    const std::vector<V3> dirs = ray_set(std::max(opts.rays, 1));
    float sky_norm = 0;   // what an open up-facing vertex collects
    for (V3 d : dirs) sky_norm += std::fabs(d.y);

    for (auto &s : mesh.surfaces) {
        const size_t nv = s.positions.size() / 3;
        s.ao.assign(nv, 1.0f);
        s.sky.assign(nv, 1.0f);
        for (size_t v = 0; v < nv; ++v) {
            const V3 p = {s.positions[v * 3], s.positions[v * 3 + 1], s.positions[v * 3 + 2]};
            V3 n = {s.normals[v * 3], s.normals[v * 3 + 1], s.normals[v * 3 + 2]};
            const float nl = std::sqrt(dot(n, n));
            if (nl < 1e-6f || bvh.tris.empty()) continue;
            n = n * (1.0f / nl);
            // A joining face (on a joint plane, facing along that axis) is hidden in a run and open at its end.
            const bool joint_x = opts.period_x > 0 && std::fabs(n.x) > 0.99f && (near(p.x, 0) || near(p.x, opts.period_x));
            const bool joint_z = opts.period_z > 0 && std::fabs(n.z) > 0.99f && (near(p.z, 0) || near(p.z, opts.period_z));
            if (joint_x || joint_z) { s.sky[v] = 0.5f; continue; }
            const V3 o = p + n * 1e-3f;
            float occ = 0, wsum = 0, sky = 0;
            for (V3 d : dirs) {
                float c = dot(d, n);
                if (c < 0) { d = d * -1.0f; c = -c; }
                wsum += c;
                const float t = bvh.nearest(o, d);
                if (t < len) occ += c * (1.0f - t / len);
                else if (t == INFINITY && d.y > 0) sky += d.y;
            }
            s.ao[v] = wsum > 0 ? std::clamp(1.0f - occ / wsum, 0.0f, 1.0f) : 1.0f;
            s.sky[v] = std::clamp(sky / sky_norm, 0.0f, 1.0f);
        }
    }
}

BakeOptions bake_options(const nlohmann::json &def, const std::string &variant, const Catalog &catalog) {
    BakeOptions o;
    for (const auto &[id, entry] : catalog.materials) {
        auto op = entry.def.find("opacity");
        if (op != entry.def.end() && op->is_number() && op->get<double>() < 1.0) o.see_through.insert(id);
    }
    auto num = [](const nlohmann::json &m, const char *k) {
        auto it = m.find(k);
        return it != m.end() && it->is_number() ? it->get<float>() : 0.0f;
    };
    auto str = [](const nlohmann::json &m, const char *k) {
        auto it = m.find(k);
        return it != m.end() && it->is_string() ? it->get<std::string>() : std::string();
    };
    auto mod = def.find("modular");
    if (mod != def.end() && mod->is_object()) {
        o.period_x = variant == str(*mod, "start")  ? num(*mod, "start_length")
                     : variant == str(*mod, "end") ? num(*mod, "end_length")
                                                   : num(*mod, "step");
    } else if (def.contains("connections") || def.contains("template")) {
        o.period_x = o.period_z = 1.0f;
    }
    return o;
}

} // namespace kitbash
