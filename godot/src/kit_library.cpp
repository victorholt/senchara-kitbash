#include "kit_library.hpp"

#include "core/catalog.hpp"

#include <godot_cpp/classes/array_mesh.hpp>
#include <godot_cpp/classes/gltf_document.hpp>
#include <godot_cpp/classes/gltf_state.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/worker_thread_pool.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/typed_array.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <vector>

namespace kitbash_godot {

namespace {
const char *LIGHT = "KitLight";
const char *POOL = "KitLightPool";
const char *NIGHT = "kitbash_night";
double g_night = 0.0;

// senchara's kit_surface.gdshader (+ kit_swap.gdshaderinc), minus its game-only includes (construction clip, see-
// through dither). Per-layer values live in a data texture (one texel per layer: emission, roughness, opacity, soft),
// not uniform arrays: the 128-entry arrays capped the material count (docs/LESSONS.md "Baked shading").
const char *SURFACE_SHADER = R"(shader_type spatial;
// KitLibrary's one material for every kit model. UV2.x is the vertex's layer in albedo_array / normal_array.
// COLOR = the builder's baked shading: rgb = ambient occlusion, a = sky visibility (white on an unbaked GLB).
uniform sampler2DArray albedo_array : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2DArray normal_array : hint_normal, filter_linear_mipmap, repeat_enable;   // RG: tangent-space xy
uniform sampler2D layer_data : filter_nearest, repeat_disable;   // x = layer: (emission, roughness, opacity, soft)
uniform float kit_ao_strength : hint_range(0.0, 1.0) = 1.0;      // 0 = ignore the baked AO
uniform float kit_ao_light_affect : hint_range(0.0, 1.0) = 0.5;  // how much AO darkens direct light too (Godot's AO_LIGHT_AFFECT)
uniform float kit_normal_depth : hint_range(0.0, 4.0) = 1.0;     // scales every layer's normal map; 0 = flat
uniform vec3 kit_sky_color : source_color = vec3(0.55, 0.62, 0.75);
uniform float kit_sky_strength : hint_range(0.0, 2.0) = 0.12;    // the soft hemisphere light: albedo x sky colour x sky visibility
instance uniform float kit_glow = 1.0;        // per model: a lamp's emission
instance uniform float kit_glow_day = -1.0;   // >= 0: a night_only lamp's glow by day; kitbash_night mixes to kit_glow
instance uniform vec4 kit_swap = vec4(-1.0);  // (from0, to0, from1, to1): a layer remap per model; -1 matches none
global uniform float kitbash_night;
#define KIT_SWAP_LAYER(l) ((l) == kit_swap.x ? kit_swap.y : ((l) == kit_swap.z ? kit_swap.w : (l)))
void fragment() {
	float layer = KIT_SWAP_LAYER(floor(UV2.x + 0.5));
	vec4 data = texelFetch(layer_data, ivec2(int(layer), 0), 0);
	ALBEDO = texture(albedo_array, vec3(UV, layer)).rgb;
	ROUGHNESS = data.y;
	float ao = mix(1.0, COLOR.r, kit_ao_strength);
	AO = ao;
	AO_LIGHT_AFFECT = kit_ao_light_affect;
	// The tangent frame from screen derivatives of the box-projected UVs (a cotangent frame): exact on each flat face,
	// and no tangents in the GLB. sign(det) keeps it right whichever way the screen's y runs.
	vec3 dp1 = dFdx(VERTEX), dp2 = dFdy(VERTEX);
	vec2 duv1 = dFdx(UV), duv2 = dFdy(UV);
	vec3 dp2perp = cross(dp2, NORMAL), dp1perp = cross(NORMAL, dp1);
	vec3 t = dp2perp * duv1.x + dp1perp * duv2.x;
	vec3 b = dp2perp * duv1.y + dp1perp * duv2.y;
	float m = max(dot(t, t), dot(b, b));
	if (m > 0.0) {
		float k = inversesqrt(m) * sign(dot(dp1, dp2perp));
		TANGENT = t * k;
		BINORMAL = -b * k;   // Godot's normal maps (OpenGL convention): +y runs toward -v
		NORMAL_MAP = vec3(texture(normal_array, vec3(UV, layer)).rg, 0.0);
		NORMAL_MAP_DEPTH = kit_normal_depth;
	}
	float glow = kit_glow_day < 0.0 ? kit_glow : mix(kit_glow_day, kit_glow, kitbash_night);
	EMISSION = ALBEDO * data.x * glow + ALBEDO * kit_sky_color * (COLOR.a * kit_sky_strength * ao);
}
)";

// senchara's kit_surface_glass.gdshader: faces whose material has `opacity` < 1; `soft` makes a light shaft or mist.
const char *GLASS_SHADER = R"(shader_type spatial;
render_mode blend_premul_alpha, depth_draw_never, cull_disabled;
uniform sampler2DArray albedo_array : source_color, filter_linear_mipmap, repeat_enable;
uniform sampler2D layer_data : filter_nearest, repeat_disable;   // x = layer: (emission, roughness, opacity, soft)
instance uniform float kit_glow = 1.0;
instance uniform float kit_glow_day = -1.0;
instance uniform vec4 kit_swap = vec4(-1.0);
global uniform float kitbash_night;
#define KIT_SWAP_LAYER(l) ((l) == kit_swap.x ? kit_swap.y : ((l) == kit_swap.z ? kit_swap.w : (l)))
varying float v_model_y;
varying float v_model_ny;
void vertex() {
	v_model_y = VERTEX.y;
	v_model_ny = NORMAL.y;
}
void fragment() {
	float layer = KIT_SWAP_LAYER(floor(UV2.x + 0.5));
	vec4 data = texelFetch(layer_data, ivec2(int(layer), 0), 0);
	ALBEDO = texture(albedo_array, vec3(UV, layer)).rgb;
	ROUGHNESS = data.y;
	EMISSION = ALBEDO * data.x * (kit_glow_day < 0.0 ? kit_glow : mix(kit_glow_day, kit_glow, kitbash_night));
	float a = data.z;
	float soft = data.w;
	if (soft > 0.0) {
		if (abs(v_model_ny) > 0.85) discard;
		float facing = abs(dot(NORMAL, VIEW));
		float edge = facing * facing * facing;
		float rise = smoothstep(0.0, 0.9, v_model_y) * (1.0 - smoothstep(1.2, 5.6, v_model_y));
		float drift = 0.78 + 0.22 * sin(v_model_y * 2.7 - TIME * 0.7 + UV.x * 6.2831853);
		EMISSION *= mix(1.0, edge * rise * drift * a * 3.0, soft);
		ALBEDO *= 1.0 - soft;
		SPECULAR = 0.5 * (1.0 - soft);
		a *= 1.0 - soft;
	}
	ALBEDO *= a;
	EMISSION *= soft > 0.0 ? 1.0 : a;
	ALPHA = a;
}
)";

// senchara's structure_light_pool.gdshader: a lamp's soft additive disc on the ground.
const char *POOL_SHADER = R"(shader_type spatial;
render_mode unshaded, blend_add, depth_draw_never, cull_disabled, shadows_disabled, fog_disabled;
instance uniform vec4 pool_color : source_color = vec4(1.0, 0.8, 0.5, 1.0);
instance uniform float pool_strength = 0.35;
instance uniform float pool_night = 0.0;   // 1: a night_only lamp, scaled by kitbash_night
global uniform float kitbash_night;
void fragment() {
	float d = length(UV - 0.5) * 2.0;
	float falloff = 1.0 - smoothstep(0.0, 1.0, d);
	ALBEDO = pool_color.rgb;
	ALPHA = falloff * falloff * pool_strength * mix(1.0, kitbash_night, pool_night);
}
)";

// Added once per process unless the project declares it (Project Settings > Shader Globals). Not via
// global_shader_parameter_get_list: that is editor-only (an error at run time, and it lists nothing).
void ensure_night_global() {
    static bool added = false;
    if (added) return;
    added = true;
    if (!ProjectSettings::get_singleton()->has_setting(String("shader_globals/") + NIGHT))
        RenderingServer::get_singleton()->global_shader_parameter_add(NIGHT, RenderingServer::GLOBAL_VAR_TYPE_FLOAT, g_night);
}

Ref<ShaderMaterial> make_material(const char *code) {
    Ref<Shader> s;
    s.instantiate();
    s->set_code(code);
    Ref<ShaderMaterial> m;
    m.instantiate();
    m->set_shader(s);
    return m;
}

// Typed reads of a catalog def: a wrong type reads as the default (nlohmann's value() would throw).
std::string str(const nlohmann::json &d, const char *key) {
    auto it = d.find(key);
    return it != d.end() && it->is_string() ? it->get<std::string>() : std::string();
}
float num(const nlohmann::json &d, const char *key, float def) {
    auto it = d.find(key);
    return it != d.end() && it->is_number() ? it->get<float>() : def;
}
String gstr(const std::string &s) { return String::utf8(s.c_str()); }

String dict_id(const Ref<Material> &m) {
    if (m.is_null()) return String();
    const Variant extras = m->get_meta("extras", Dictionary());
    return extras.get_type() == Variant::DICTIONARY ? String(Dictionary(extras).get("kit_material", "")) : String();
}

struct Bucket {
    PackedVector3Array v, n;
    PackedVector2Array u, u2;
    PackedColorArray c;   // the baked shading (COLOR_0); white where a GLB has none
    PackedInt32Array i;
};

// senchara's KitSurface append(): a surface's arrays into the bucket, every vertex's UV2 = (layer, 0).
void append(Bucket &b, const Array &arrays, float layer) {
    const int base = b.v.size();
    const PackedVector3Array verts = arrays[Mesh::ARRAY_VERTEX];
    const int count = verts.size();
    b.v.append_array(verts);
    const Variant nv = arrays[Mesh::ARRAY_NORMAL];
    if (nv.get_type() == Variant::PACKED_VECTOR3_ARRAY && PackedVector3Array(nv).size() == count) b.n.append_array(nv);
    else b.n.resize(b.n.size() + count);
    const Variant uv = arrays[Mesh::ARRAY_TEX_UV];
    if (uv.get_type() == Variant::PACKED_VECTOR2_ARRAY && PackedVector2Array(uv).size() == count) b.u.append_array(uv);
    else b.u.resize(b.u.size() + count);
    const Variant cv = arrays[Mesh::ARRAY_COLOR];
    if (cv.get_type() == Variant::PACKED_COLOR_ARRAY && PackedColorArray(cv).size() == count) b.c.append_array(cv);
    else for (int k = 0; k < count; k++) b.c.append(Color(1, 1, 1, 1));
    const int at2 = b.u2.size();
    b.u2.resize(at2 + count);
    for (int k = 0; k < count; k++) b.u2.set(at2 + k, Vector2(layer, 0.0f));
    const Variant idx_v = arrays[Mesh::ARRAY_INDEX];
    const PackedInt32Array idx = idx_v.get_type() == Variant::PACKED_INT32_ARRAY ? PackedInt32Array(idx_v) : PackedInt32Array();
    const int ati = b.i.size();
    const int n = idx.is_empty() ? count : idx.size();
    b.i.resize(ati + n);
    int32_t *out = b.i.ptrw();
    for (int k = 0; k < n; k++) out[ati + k] = base + (idx.is_empty() ? k : idx[k]);
}

void meshes(Node *n, std::vector<MeshInstance3D *> &out) {
    if (auto *mi = Object::cast_to<MeshInstance3D>(n); mi != nullptr && mi->get_mesh().is_valid()) out.push_back(mi);
    for (int i = 0; i < n->get_child_count(); i++) meshes(n->get_child(i), out);
}

Transform3D relative(Node *n, Node *root) {
    Transform3D t;
    for (Node *p = n; p != nullptr && p != root; p = p->get_parent())
        if (auto *s = Object::cast_to<Node3D>(p)) t = s->get_transform() * t;
    return t;
}

// A tangent-space normal map (RG8: x, y; the shader rebuilds z) from a layer's luminance as height: a wrapping Sobel,
// slope x `strength` (the layers tile, so their normal maps do too). +y runs toward -v (rows up), the OpenGL
// convention Godot uses, the same as a supplied `normal_image`.
Ref<Image> normal_from_height(const Ref<Image> &albedo, float strength) {
    const int n = KitLibrary::LAYER;
    const PackedByteArray px = albedo->get_data();   // RGBA8, n x n, no mipmaps yet
    std::vector<float> h(size_t(n) * n);
    for (int i = 0; i < n * n; i++) h[size_t(i)] = (0.2126f * px[i * 4] + 0.7152f * px[i * 4 + 1] + 0.0722f * px[i * 4 + 2]) / 255.0f;
    PackedByteArray out;
    out.resize(int64_t(n) * n * 2);
    uint8_t *o = out.ptrw();
    auto at = [&](int x, int y) { return h[size_t(((y + n) % n) * n + (x + n) % n)]; };
    for (int y = 0; y < n; y++) {
        for (int x = 0; x < n; x++) {
            const float gx = (at(x + 1, y - 1) + 2 * at(x + 1, y) + at(x + 1, y + 1) - at(x - 1, y - 1) - 2 * at(x - 1, y) - at(x - 1, y + 1)) / 8;
            const float gy = (at(x - 1, y + 1) + 2 * at(x, y + 1) + at(x + 1, y + 1) - at(x - 1, y - 1) - 2 * at(x, y - 1) - at(x + 1, y - 1)) / 8;
            // height slope per texel -> normal; 24 texels of run per unit of height keeps the default modest
            Vector3 nm(-gx * strength * 24.0f, gy * strength * 24.0f, 1.0f);
            nm.normalize();
            o[(y * n + x) * 2] = uint8_t(CLAMP(nm.x * 127.5f + 128.0f, 0.0f, 255.0f));
            o[(y * n + x) * 2 + 1] = uint8_t(CLAMP(nm.y * 127.5f + 128.0f, 0.0f, 255.0f));
        }
    }
    return Image::create_from_data(n, n, false, Image::FORMAT_RG8, out);
}

// ---- our own GLB reader (prepare_model): the subset core/glb_writer.cpp writes -- one binary buffer, float
// attributes, unsigned indices, triangles, nodes moved by `translation` only. Pure C++ over the bytes plus Packed
// arrays, so it runs on any thread. The json is built without exceptions (the extension has none): every read checks
// its type first. Returns "" or why the file is outside the subset (then the GLTFDocument path decodes it).
using nlohmann::json;
const json *field(const json &o, const char *k) {
    if (!o.is_object()) return nullptr;
    auto it = o.find(k);
    return it == o.end() ? nullptr : &*it;
}
bool index_of(const json *v, size_t &out) {
    if (v == nullptr || !v->is_number_unsigned()) return false;
    out = v->get<size_t>();
    return true;
}
const json *item(const json &o, const char *k, size_t i) {
    const json *a = field(o, k);
    return a != nullptr && a->is_array() && i < a->size() ? &(*a)[i] : nullptr;
}

struct Acc { const uint8_t *p = nullptr; size_t count = 0, stride = 0; int type = 0, comps = 0; };
bool accessor(const json &doc, const uint8_t *bin, size_t bin_len, const json *ref, Acc &a) {
    size_t i = 0, vi = 0;
    if (!index_of(ref, i)) return false;
    const json *x = item(doc, "accessors", i);
    if (x == nullptr || field(*x, "sparse") || !index_of(field(*x, "bufferView"), vi)) return false;
    const json *norm = field(*x, "normalized"), *ty = field(*x, "type"), *ct = field(*x, "componentType"), *n = field(*x, "count");
    if ((norm && !(norm->is_boolean() && !norm->get<bool>())) || !ty || !ty->is_string() || !ct || !ct->is_number_unsigned() ||
        !index_of(n, a.count))
        return false;
    const std::string t = ty->get<std::string>();
    a.comps = t == "SCALAR" ? 1 : t == "VEC2" ? 2 : t == "VEC3" ? 3 : t == "VEC4" ? 4 : 0;
    a.type = ct->get<int>();
    const size_t csize = a.type == 5126 || a.type == 5125 ? 4 : a.type == 5123 ? 2 : a.type == 5121 ? 1 : 0;
    const json *bv = item(doc, "bufferViews", vi);
    size_t buf = 0, off = 0, aoff = 0, stride = 0, blen = 0;
    if (a.comps == 0 || csize == 0 || bv == nullptr || (field(*bv, "buffer") && (!index_of(field(*bv, "buffer"), buf) || buf != 0)) ||
        (field(*bv, "byteOffset") && !index_of(field(*bv, "byteOffset"), off)) ||
        (field(*x, "byteOffset") && !index_of(field(*x, "byteOffset"), aoff)) ||
        (field(*bv, "byteStride") && !index_of(field(*bv, "byteStride"), stride)) || !index_of(field(*bv, "byteLength"), blen))
        return false;
    a.stride = stride != 0 ? stride : csize * size_t(a.comps);
    const size_t end = a.count == 0 ? 0 : aoff + (a.count - 1) * a.stride + csize * size_t(a.comps);
    if (off + blen > bin_len || end > blen) return false;
    a.p = bin + off + aoff;
    return true;
}
float f32(const uint8_t *p) { float f; std::memcpy(&f, p, 4); return f; }   // GLB is little-endian, as every target is

String read_glb(const PackedByteArray &bytes, const HashMap<String, int64_t> &layers, const PackedFloat32Array &opacity,
                KitLibrary::PreparedModel &out) {
    const uint8_t *b = bytes.ptr();
    const size_t len = size_t(bytes.size());
    auto u32 = [&](size_t at) { uint32_t v; std::memcpy(&v, b + at, 4); return v; };
    if (len < 28 || u32(0) != 0x46546C67 || u32(4) != 2) return "not a binary glTF 2";
    const size_t jlen = u32(12);
    if (u32(16) != 0x4E4F534A || 20 + jlen + 8 > len) return "no JSON chunk";
    const size_t bin_at = 20 + jlen + 8, bin_len = u32(20 + jlen);
    if (u32(20 + jlen + 4) != 0x004E4942 || bin_at + bin_len > len) return "no BIN chunk";
    const json doc = json::parse(b + 20, b + 20 + jlen, nullptr, false);
    if (doc.is_discarded() || !doc.is_object()) return "unreadable JSON";
    for (const char *k : {"textures", "images", "skins", "animations", "cameras", "extensionsUsed"})
        if (field(doc, k)) return String("has ") + k;
    size_t scene = 0;
    if (field(doc, "scene") && !index_of(field(doc, "scene"), scene)) return "bad scene";
    const json *sc = item(doc, "scenes", scene), *roots = sc ? field(*sc, "nodes") : nullptr;
    if (roots == nullptr || !roots->is_array()) return "no scene nodes";
    const uint8_t *bin = b + bin_at;
    // nodes depth first, parents before children, as GLTFDocument makes them (under a root named after the file)
    std::vector<std::pair<size_t, int>> todo;
    for (size_t k = roots->size(); k-- > 0;) {
        size_t r = 0;
        if (!index_of(&(*roots)[k], r)) return "bad scene node";
        todo.push_back({r, -1});
    }
    out.root = out.path.get_file().get_basename();
    if (out.root.is_empty() || out.root.validate_node_name() != out.root) return "a file name GLTFDocument would change";
    std::vector<String> names = {out.root};
    while (!todo.empty()) {
        const auto [ni, parent] = todo.back();
        todo.pop_back();
        const json *n = item(doc, "nodes", ni);
        if (n == nullptr || out.nodes.size() > 4096) return "bad node";
        for (const char *k : {"rotation", "scale", "matrix", "skin", "camera", "weights", "extensions"})
            if (field(*n, k)) return String("a node with ") + k;
        KitLibrary::PreparedModel::Node node;
        node.parent = parent;
        const json *nm = field(*n, "name");
        if (nm == nullptr || !nm->is_string()) return "a node without a name";
        node.name = String::utf8(nm->get<std::string>().c_str());
        // GLTFDocument rewrites names it cannot use and numbers repeats: leave those to it
        if (node.name.is_empty() || node.name.validate_node_name() != node.name || node.name.contains("%") ||
            std::find(names.begin(), names.end(), node.name) != names.end())
            return "a node name GLTFDocument would change";
        names.push_back(node.name);
        if (const json *t = field(*n, "translation")) {
            if (!t->is_array() || t->size() != 3 || !(*t)[0].is_number() || !(*t)[1].is_number() || !(*t)[2].is_number())
                return "bad translation";
            node.at = Vector3((*t)[0].get<double>(), (*t)[1].get<double>(), (*t)[2].get<double>());
        }
        if (const json *mref = field(*n, "mesh")) {
            size_t mi = 0;
            const json *m = index_of(mref, mi) ? item(doc, "meshes", mi) : nullptr;
            const json *prims = m ? field(*m, "primitives") : nullptr;
            if (prims == nullptr || !prims->is_array() || prims->empty()) return "bad mesh";
            node.mesh = true;
            KitLibrary::PreparedModel::Surface solid, glass;
            glass.glass = true;
            for (const json &pr : *prims) {
                const json *mode = field(pr, "mode"), *attrs = field(pr, "attributes");
                size_t mat = 0;
                if ((mode && !(mode->is_number_unsigned() && mode->get<int>() == 4)) || attrs == nullptr || field(pr, "targets") ||
                    !index_of(field(pr, "material"), mat))
                    return "not a plain triangle primitive";
                const json *md = item(doc, "materials", mat), *ex = md ? field(*md, "extras") : nullptr;
                const json *km = ex ? field(*ex, "kit_material") : nullptr;
                if (km == nullptr || !km->is_string()) return "an untagged material";
                const int64_t *layer = layers.getptr(String::utf8(km->get<std::string>().c_str()));
                if (layer == nullptr) return "an unknown kit material";
                for (auto it = attrs->begin(); it != attrs->end(); ++it)
                    if (it.key() != "POSITION" && it.key() != "NORMAL" && it.key() != "TEXCOORD_0" && it.key() != "COLOR_0")
                        return String("an attribute ") + it.key().c_str();
                Acc P, Nm, U, C, I;
                if (!accessor(doc, bin, bin_len, field(*attrs, "POSITION"), P) || P.type != 5126 || P.comps != 3) return "bad POSITION";
                const size_t nv = P.count;
                const bool has_n = field(*attrs, "NORMAL"), has_u = field(*attrs, "TEXCOORD_0"), has_c = field(*attrs, "COLOR_0");
                if (has_n && (!accessor(doc, bin, bin_len, field(*attrs, "NORMAL"), Nm) || Nm.type != 5126 || Nm.comps != 3 || Nm.count != nv))
                    return "bad NORMAL";
                if (!has_n) return "no NORMAL (GLTFDocument would make them)";
                if (has_u && (!accessor(doc, bin, bin_len, field(*attrs, "TEXCOORD_0"), U) || U.type != 5126 || U.comps != 2 || U.count != nv))
                    return "bad TEXCOORD_0";
                if (has_c && (!accessor(doc, bin, bin_len, field(*attrs, "COLOR_0"), C) || C.type != 5126 || C.comps < 3 || C.count != nv))
                    return "bad COLOR_0";
                if (!accessor(doc, bin, bin_len, field(pr, "indices"), I) || I.comps != 1 || I.type == 5126 || I.count % 3 != 0)
                    return "bad indices";
                KitLibrary::PreparedModel::Surface &s = opacity[*layer] < 1.0f ? glass : solid;
                const int base = int(s.v.size());
                s.v.resize(base + int64_t(nv));
                s.n.resize(base + int64_t(nv));
                s.u.resize(base + int64_t(nv));
                s.u2.resize(base + int64_t(nv));
                s.c.resize(base + int64_t(nv));
                Vector3 *v = s.v.ptrw(), *nn = s.n.ptrw();
                Vector2 *u = s.u.ptrw(), *u2 = s.u2.ptrw();
                Color *c = s.c.ptrw();
                for (size_t k = 0; k < nv; ++k) {
                    const uint8_t *pp = P.p + k * P.stride, *np = Nm.p + k * Nm.stride;
                    v[base + k] = Vector3(f32(pp), f32(pp + 4), f32(pp + 8));
                    nn[base + k] = Vector3(f32(np), f32(np + 4), f32(np + 8));
                    u[base + k] = has_u ? Vector2(f32(U.p + k * U.stride), f32(U.p + k * U.stride + 4)) : Vector2();
                    u2[base + k] = Vector2(float(*layer), 0.0f);
                    const uint8_t *cp = has_c ? C.p + k * C.stride : nullptr;
                    c[base + k] = cp ? Color(f32(cp), f32(cp + 4), f32(cp + 8), C.comps == 4 ? f32(cp + 12) : 1.0f) : Color(1, 1, 1, 1);
                }
                const int64_t at = s.i.size();
                s.i.resize(at + int64_t(I.count));
                int32_t *ix = s.i.ptrw();
                for (size_t k = 0; k < I.count; ++k) {
                    const uint8_t *q = I.p + k * I.stride;
                    uint32_t x = I.type == 5125 ? u32(size_t(q - b)) : I.type == 5123 ? uint32_t(q[0] | (q[1] << 8)) : q[0];
                    if (x >= nv) return "an index past its vertices";
                    // GLTFDocument turns glTF's counter-clockwise front faces into Godot's clockwise ones: (a, c, b)
                    ix[at + int64_t(k - k % 3 + (k % 3 == 0 ? 0 : 3 - k % 3))] = base + int32_t(x);
                }
            }
            for (KitLibrary::PreparedModel::Surface *sf : {&solid, &glass})
                if (!sf->i.is_empty()) node.surfaces.push_back(std::move(*sf));
        }
        out.nodes.push_back(std::move(node));
        if (const json *ch = field(*n, "children")) {
            if (!ch->is_array()) return "bad children";
            for (size_t k = ch->size(); k-- > 0;) {
                size_t ci = 0;
                if (!index_of(&(*ch)[k], ci)) return "bad child";
                todo.push_back({ci, int(out.nodes.size() - 1)});
            }
        }
    }
    return "";
}

Color colour_of(const Variant &v) {
    if (v.get_type() == Variant::COLOR) return v;
    if (v.get_type() == Variant::STRING && Color::html_is_valid(v)) return Color::html(v);
    if (v.get_type() == Variant::ARRAY && Array(v).size() >= 3) {
        const Array c = v;
        return Color(double(c[0]), double(c[1]), double(c[2]));
    }
    return Color(1, 1, 1);
}
} // namespace

// ---- KitLight --------------------------------------------------------------------------------------------------

void KitLight::setup(double energy, double flicker, bool night_only, Vector3 seed_pos) {
    base_energy_ = energy;
    flicker_ = CLAMP(flicker, 0.0, 1.0);
    night_only_ = night_only;
    phase_ = Math::fposmod(double(seed_pos.x) * 12.9898 + double(seed_pos.z) * 78.233, Math_TAU);
    update_energy();
    set_process(flicker_ > 0.0 || night_only_);
}

double KitLight::wobble(double t, double phase) {
    return 0.5 * Math::sin(t * 7.3 + phase) + 0.3 * Math::sin(t * 13.1 + phase * 1.7) + 0.2 * Math::sin(t * 23.9 + phase * 2.3);
}

void KitLight::update_energy() {
    const double t = double(Time::get_singleton()->get_ticks_msec()) / 1000.0;
    const double e = base_energy_ * (night_only_ ? g_night : 1.0) * (1.0 + 0.5 * flicker_ * wobble(t, phase_));
    set_param(PARAM_ENERGY, e);
    set_visible(e > 0.0);
}

void KitLight::_process(double) { update_energy(); }

void KitLight::_bind_methods() {
    ClassDB::bind_static_method("KitLight", D_METHOD("wobble", "t", "phase"), &KitLight::wobble);
}

// ---- KitLibrary ------------------------------------------------------------------------------------------------

KitLibrary::~KitLibrary() { clear_cache(); }

void KitLibrary::clear_cache() {
    std::vector<int64_t> tasks;   // a worker still reading uses this library: wait for it
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const KeyValue<String, Pending> &e : pending_) if (e.value.task >= 0) tasks.push_back(e.value.task);
    }
    for (int64_t t : tasks) WorkerThreadPool::get_singleton()->wait_for_task_completion(t);
    std::lock_guard<std::mutex> lock(mutex_);
    pending_.clear();
    for (const KeyValue<String, Node3D *> &e : templates_) memdelete(e.value);
    templates_.clear();
}

bool KitLibrary::load(const PackedStringArray &data_dirs) { return finish(*prepare(data_dirs)); }

std::shared_ptr<KitLibrary::Prepared> KitLibrary::prepare(const PackedStringArray &data_dirs) {
    auto out = std::make_shared<Prepared>();
    Prepared &prep = *out;
    std::vector<std::string> dirs;
    for (const String &d : data_dirs) dirs.push_back(d.utf8().get_data());
    auto cat = kitbash::Catalog::load(dirs);
    if (!cat) {
        UtilityFunctions::printerr("KitLibrary.load: ", gstr(cat.error()));
        return out;
    }
    for (const auto &w : cat->warnings) UtilityFunctions::push_warning("KitLibrary.load: ", gstr(w));

    TypedArray<Image> &images = prep.images, &normals = prep.normals;
    PackedFloat32Array &glow = prep.glow, &rough = prep.rough, &soft = prep.soft;
    for (const auto &[id_s, entry] : cat->materials) {   // std::map: layers in id order, the same on every run
        const nlohmann::json &d = entry.def;
        const String id = gstr(id_s);
        // An `image` (or a rendered recipe's `outputs.albedo`) is relative to the dir that holds kit_materials/.
        const std::filesystem::path root = std::filesystem::u8path(entry.file).parent_path().parent_path();
        std::string rel = str(d, "image");
        const bool required = !rel.empty();
        if (rel.empty() && d.contains("outputs") && d["outputs"].is_object()) rel = str(d["outputs"], "albedo");
        const std::string tint_s = str(d, "tint");
        const Color tint = Color::html_is_valid(gstr(tint_s)) ? Color::html(gstr(tint_s)) : Color(1, 1, 1);
        Ref<Image> img;
        String loaded;
        if (!rel.empty()) {
            const auto u8 = (root / std::filesystem::u8path(rel)).u8string();   // char8_t under C++20 (the app)
            const String path = gstr(std::string(u8.begin(), u8.end()));
            std::error_code ec;
            if (std::filesystem::exists(std::filesystem::u8path(path.utf8().get_data()), ec)) {
                img.instantiate();
                if (img->load(path) != OK) {
                    UtilityFunctions::printerr("KitLibrary.load: ", id, ": ", path, " is not a readable image; using its tint");
                    img.unref();
                } else {
                    loaded = path;
                }
            } else if (required) {
                UtilityFunctions::printerr("KitLibrary.load: ", id, ": ", path, " does not exist; using its tint");
            }
        }
        if (img.is_valid()) {
            if (img->get_format() != Image::FORMAT_RGBA8) img->convert(Image::FORMAT_RGBA8);
            if (img->get_width() != LAYER || img->get_height() != LAYER) {
                UtilityFunctions::push_warning(vformat("KitLibrary.load: %s: %s is %dx%d; resized to %d", id, loaded,
                                                       img->get_width(), img->get_height(), LAYER));
                img->resize(LAYER, LAYER, Image::INTERPOLATE_LANCZOS);
            }
            if (tint != Color(1, 1, 1)) {   // senchara's tint_image: the tint bakes into the layer
                PackedByteArray px = img->get_data();
                const float t[4] = {tint.r, tint.g, tint.b, tint.a};
                uint8_t *p = px.ptrw();
                for (int64_t k = 0; k < int64_t(LAYER) * LAYER * 4; k++)
                    p[k] = uint8_t(CLAMP(float(p[k]) * t[k & 3], 0.0f, 255.0f));
                img->set_data(LAYER, LAYER, false, Image::FORMAT_RGBA8, px);
            }
        } else {
            img = Image::create_empty(LAYER, LAYER, false, Image::FORMAT_RGBA8);
            img->fill(tint);
        }
        // The normal map: `normal_image` (OpenGL convention) when it loads, else derived from this albedo.
        const float strength = CLAMP(num(d, "normal_strength", 1.0f), 0.0f, 8.0f);
        Ref<Image> nrm;
        String normal_loaded;
        if (const std::string nrel = str(d, "normal_image"); !nrel.empty()) {
            const auto u8 = (root / std::filesystem::u8path(nrel)).u8string();
            const String path = gstr(std::string(u8.begin(), u8.end()));
            nrm.instantiate();
            if (nrm->load(path) != OK) {
                UtilityFunctions::printerr("KitLibrary.load: ", id, ": normal_image ", path, " is not readable; deriving it");
                nrm.unref();
            } else {
                normal_loaded = path;
                nrm->convert(Image::FORMAT_RGBA8);
                if (nrm->get_width() != LAYER || nrm->get_height() != LAYER) nrm->resize(LAYER, LAYER, Image::INTERPOLATE_CUBIC);
                PackedByteArray src = nrm->get_data(), rg;
                rg.resize(int64_t(LAYER) * LAYER * 2);
                for (int64_t k = 0; k < int64_t(LAYER) * LAYER; k++) {   // xy scaled by the strength about the flat 128
                    rg.set(k * 2, uint8_t(CLAMP(128.0f + (float(src[k * 4]) - 128.0f) * strength, 0.0f, 255.0f)));
                    rg.set(k * 2 + 1, uint8_t(CLAMP(128.0f + (float(src[k * 4 + 1]) - 128.0f) * strength, 0.0f, 255.0f)));
                }
                nrm = Image::create_from_data(LAYER, LAYER, false, Image::FORMAT_RG8, rg);
            }
        }
        if (nrm.is_null()) nrm = normal_from_height(img, strength);
        nrm->generate_mipmaps();
        normals.append(nrm);
        img->generate_mipmaps();
        const int64_t layer = images.size();
        images.append(img);
        const float op = CLAMP(num(d, "opacity", 1.0f), 0.05f, 1.0f);
        const float em = CLAMP(num(d, "emission", 0.0f), 0.0f, 16.0f);
        const float ro = CLAMP(num(d, "roughness", 0.85f), 0.0f, 1.0f);
        const float so = op < 1.0f ? CLAMP(num(d, "soft", 0.0f), 0.0f, 1.0f) : 0.0f;
        glow.append(em);
        rough.append(ro);
        soft.append(so);
        prep.opacity.append(op);
        prep.ids.append(id);
        prep.layers.insert(id, layer);
        Dictionary info;
        info["layer"] = layer;
        info["image"] = loaded;
        info["tint"] = tint;
        info["roughness"] = ro;
        info["emission"] = em;
        info["opacity"] = op;
        info["soft"] = so;
        info["normal_image"] = normal_loaded;
        info["normal_strength"] = strength;
        prep.info.insert(id, info);
    }
    if (images.is_empty()) {
        UtilityFunctions::printerr("KitLibrary.load: no kit materials under ", data_dirs);
        return out;
    }
    if (images.size() > MAX_LAYERS) {
        UtilityFunctions::printerr(vformat("KitLibrary.load: %d kit materials; at most %d fit one texture array",
                                           images.size(), MAX_LAYERS));
        return out;
    }
    prep.ok = true;
    return out;
}

bool KitLibrary::finish(const Prepared &p) {
    clear_cache();
    warned_.clear();
    ids_ = p.ids;
    layers_ = p.layers;
    info_ = p.info;
    opacity_ = p.opacity;
    if (!p.ok) return false;
    const TypedArray<Image> &images = p.images, &normals = p.normals;
    const PackedFloat32Array &glow = p.glow, &rough = p.rough, &soft = p.soft;
    albedo_.instantiate();
    albedo_->create_from_images(images);
    normal_.instantiate();
    normal_->create_from_images(normals);
    // One RGBAF texel per layer: (emission, roughness, opacity, soft), read with texelFetch by the shaders.
    PackedFloat32Array data;
    for (int64_t k = 0; k < images.size(); k++) data.append_array(PackedFloat32Array({glow[k], rough[k], opacity_[k], soft[k]}));
    data_ = ImageTexture::create_from_image(Image::create_from_data(images.size(), 1, false, Image::FORMAT_RGBAF,
                                                                    data.to_byte_array()));
    ensure_night_global();   // before the shaders compile: they read it
    material_ = make_material(SURFACE_SHADER);
    glass_ = make_material(GLASS_SHADER);
    for (const Ref<ShaderMaterial> &m : {material_, glass_}) {
        m->set_shader_parameter("albedo_array", albedo_);
        m->set_shader_parameter("layer_data", data_);
    }
    material_->set_shader_parameter("normal_array", normal_);
    pool_ = make_material(POOL_SHADER);
    return true;
}

int64_t KitLibrary::layer_of(const String &id) const {
    const auto *e = layers_.getptr(id);
    return e != nullptr ? *e : -1;
}

Dictionary KitLibrary::material_info(const String &id) const {
    const auto *e = info_.getptr(id);
    return e != nullptr ? *e : Dictionary();
}

Node3D *KitLibrary::cached(const String &glb_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    Node3D **t = templates_.getptr(glb_path);
    return t != nullptr ? *t : nullptr;
}

Node3D *KitLibrary::instantiate(const String &glb_path) {
    if (material_.is_null()) {
        UtilityFunctions::printerr("KitLibrary.instantiate: ", glb_path, ": load() the library first");
        return nullptr;
    }
    if (Node3D *t = cached(glb_path)) return Object::cast_to<Node3D>(t->duplicate());
    Pending p;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (Pending *e = pending_.getptr(glb_path)) p = *e;
    }
    if (p.task >= 0) {   // requested: wait for its worker (if it is still reading), then finish it here
        WorkerThreadPool::get_singleton()->wait_for_task_completion(p.task);
        std::lock_guard<std::mutex> lock(mutex_);
        p = pending_.has(glb_path) ? pending_[glb_path] : Pending();
        pending_.erase(glb_path);
    }
    if (p.result) return finish_model(p.result);
    Node3D *t = decode(glb_path);
    return t != nullptr ? Object::cast_to<Node3D>(t->duplicate()) : nullptr;
}

Node3D *KitLibrary::decode(const String &glb_path) {
    if (Node3D *t = cached(glb_path)) return t;
    {
        Ref<GLTFDocument> doc;
        doc.instantiate();
        Ref<GLTFState> state;
        state.instantiate();
        const Error err = doc->append_from_file(glb_path, state);
        if (err != OK) {
            UtilityFunctions::printerr("KitLibrary.instantiate: ", glb_path, ": not a readable glTF (error ", int(err), ")");
            return nullptr;
        }
        Node *scene = doc->generate_scene(state);
        Node3D *root = Object::cast_to<Node3D>(scene);
        if (root == nullptr) {
            UtilityFunctions::printerr("KitLibrary.instantiate: ", glb_path, ": the glTF has no 3D scene");
            if (scene != nullptr) memdelete(scene);
            return nullptr;
        }
        convert(root, glb_path);
        std::lock_guard<std::mutex> lock(mutex_);
        templates_.insert(glb_path, root);
        return root;
    }
}

std::shared_ptr<KitLibrary::PreparedModel> KitLibrary::prepare_model(const String &glb_path) const {
    auto out = std::make_shared<PreparedModel>();
    out->path = glb_path;
    if (material_.is_null()) {
        out->error = "load() the library first";
        return out;
    }
    const PackedByteArray bytes = FileAccess::get_file_as_bytes(glb_path);
    if (bytes.is_empty()) {
        out->error = "not a readable file";
        return out;
    }
    const String why = read_glb(bytes, layers_, opacity_, *out);
    if (!why.is_empty()) {   // outside the subset: GLTFDocument decodes it on the main thread
        out->nodes.clear();
        out->fallback = true;
        out->error = why;
    }
    return out;
}

Node3D *KitLibrary::finish_model(const std::shared_ptr<PreparedModel> &prepared) {
    if (!prepared) return nullptr;
    const PreparedModel &p = *prepared;
    if (Node3D *t = cached(p.path)) return Object::cast_to<Node3D>(t->duplicate());
    if (material_.is_null()) {
        UtilityFunctions::printerr("KitLibrary.finish_model: ", p.path, ": load() the library first");
        return nullptr;
    }
    if (p.fallback || !p.error.is_empty()) {
        if (!p.fallback) {
            UtilityFunctions::printerr("KitLibrary.instantiate: ", p.path, ": ", p.error);
            return nullptr;
        }
        Node3D *t = decode(p.path);
        return t != nullptr ? Object::cast_to<Node3D>(t->duplicate()) : nullptr;
    }
    Node3D *root = memnew(Node3D);
    root->set_name(p.root);
    std::vector<Node3D *> made;
    for (const PreparedModel::Node &n : p.nodes) {
        Node3D *node = nullptr;
        if (n.mesh) {
            MeshInstance3D *mi = memnew(MeshInstance3D);
            Ref<ArrayMesh> mesh;
            mesh.instantiate();
            for (const PreparedModel::Surface &s : n.surfaces) {
                Array arrays;
                arrays.resize(Mesh::ARRAY_MAX);
                arrays[Mesh::ARRAY_VERTEX] = s.v;
                arrays[Mesh::ARRAY_NORMAL] = s.n;
                arrays[Mesh::ARRAY_TEX_UV] = s.u;
                arrays[Mesh::ARRAY_TEX_UV2] = s.u2;
                arrays[Mesh::ARRAY_COLOR] = s.c;
                arrays[Mesh::ARRAY_INDEX] = s.i;
                mesh->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
                mesh->surface_set_material(mesh->get_surface_count() - 1, s.glass ? glass_ : material_);
            }
            mi->set_mesh(mesh);
            node = mi;
        } else {
            node = memnew(Node3D);
        }
        node->set_name(n.name);
        node->set_position(n.at);
        (n.parent < 0 ? root : made[size_t(n.parent)])->add_child(node);
        made.push_back(node);
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        templates_.insert(p.path, root);
    }
    return Object::cast_to<Node3D>(root->duplicate());
}

namespace {
struct Job { KitLibrary *lib; String path; };
} // namespace

void KitLibrary::request_task(void *job) {
    Job *j = static_cast<Job *>(job);
    std::shared_ptr<PreparedModel> r = j->lib->prepare_model(j->path);
    {
        std::lock_guard<std::mutex> lock(j->lib->mutex_);
        if (Pending *e = j->lib->pending_.getptr(j->path)) e->result = r;
    }
    delete j;
}

void KitLibrary::request(const String &glb_path) {
    if (material_.is_null()) {
        UtilityFunctions::printerr("KitLibrary.request: ", glb_path, ": load() the library first");
        return;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (templates_.has(glb_path) || pending_.has(glb_path)) return;
    Pending &p = pending_[glb_path];   // in before the task starts: the worker fills its result
    p.task = WorkerThreadPool::get_singleton()->add_native_task(&KitLibrary::request_task, new Job{this, glb_path}, false,
                                                               "KitLibrary.request");
}

bool KitLibrary::is_ready(const String &glb_path) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (templates_.has(glb_path)) return true;
    const Pending *p = pending_.getptr(glb_path);
    return p != nullptr && p->result != nullptr;
}

// senchara's KitSurface::_convert_mesh: the tagged surfaces merge into ONE surface on the shared material (and one on
// the glass twin when any is translucent), after any kept untagged surfaces. Named parts are their own MeshInstance3D
// (the GLB's per-node meshes), so each is converted on its own and stays a separate child.
void KitLibrary::convert(Node *node, const String &path) {
    for (int c = 0; c < node->get_child_count(); c++) convert(node->get_child(c), path);
    MeshInstance3D *mi = Object::cast_to<MeshInstance3D>(node);
    if (mi == nullptr || mi->get_mesh().is_null()) return;
    const Ref<Mesh> src = mi->get_mesh();
    Ref<ArrayMesh> out;
    out.instantiate();
    Bucket solid, glass;
    bool tagged = false;
    for (int i = 0; i < src->get_surface_count(); i++) {
        const Ref<Material> mat = src->surface_get_material(i);
        const String id = dict_id(mat);
        const Array arrays = src->surface_get_arrays(i);
        const int64_t layer = layer_of(id);
        if (layer < 0) {
            if (!id.is_empty() && !warned_.has(id)) {
                warned_.insert(id, true);
                UtilityFunctions::printerr("KitLibrary.instantiate: ", path, ": unknown kit material ", id,
                                           "; keeping its own material");
            }
            out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, arrays);
            out->surface_set_material(out->get_surface_count() - 1, mat);
            continue;
        }
        tagged = true;
        append(opacity_[layer] < 1.0f ? glass : solid, arrays, float(layer));
    }
    if (!tagged) return;   // not a kit mesh: left as loaded
    for (int g = 0; g < 2; g++) {
        const Bucket &b = g == 1 ? glass : solid;
        if (b.i.is_empty()) continue;
        Array merged;
        merged.resize(Mesh::ARRAY_MAX);
        merged[Mesh::ARRAY_VERTEX] = b.v;
        merged[Mesh::ARRAY_NORMAL] = b.n;
        merged[Mesh::ARRAY_TEX_UV] = b.u;
        merged[Mesh::ARRAY_TEX_UV2] = b.u2;
        merged[Mesh::ARRAY_COLOR] = b.c;
        merged[Mesh::ARRAY_INDEX] = b.i;
        out->add_surface_from_arrays(Mesh::PRIMITIVE_TRIANGLES, merged);
        out->surface_set_material(out->get_surface_count() - 1, g == 1 ? glass_ : material_);
    }
    mi->set_mesh(out);
}

bool KitLibrary::uses_kit(MeshInstance3D *mi) const {
    const Ref<Mesh> mesh = mi->get_mesh();
    if (mesh.is_null() || material_.is_null()) return false;
    for (int i = 0; i < mesh->get_surface_count(); i++) {
        const Ref<Material> m = mesh->surface_get_material(i);
        if (m == material_ || m == glass_) return true;
    }
    return false;
}

void KitLibrary::set_kit_param(Node *node, const StringName &name, const Variant &value) const {
    std::vector<MeshInstance3D *> found;
    meshes(node, found);
    for (MeshInstance3D *mi : found)
        if (uses_kit(mi)) mi->set_instance_shader_parameter(name, value);
}

Vector4 KitLibrary::swap_vector(const PackedStringArray &pairs) const {
    Vector4 v(-1, -1, -1, -1);
    int slot = 0;
    for (int64_t i = 0; i + 1 < pairs.size() && slot < 2; i += 2) {
        const int64_t a = layer_of(pairs[i]), b = layer_of(pairs[i + 1]);
        if (a < 0 || b < 0) continue;
        v[slot * 2] = real_t(a);
        v[slot * 2 + 1] = real_t(b);
        slot++;
    }
    return v;
}

void KitLibrary::set_swap(Node *node, const PackedStringArray &pairs) const {
    if (node != nullptr) set_kit_param(node, "kit_swap", swap_vector(pairs));
}

void KitLibrary::set_night(double night) {
    g_night = CLAMP(night, 0.0, 1.0);
    ensure_night_global();
    RenderingServer::get_singleton()->global_shader_parameter_set(NIGHT, g_night);
}

double KitLibrary::get_night() { return g_night; }

// senchara's StructureLight::apply, for one kit model. Fields (all optional): color (Color, "#rrggbb" or [r,g,b]),
// energy (0 = glow only, no OmniLight), range 4, height 1, at [x,y,z] (model-local, replaces centre+height), flicker
// 0..1, night_only, emission 1 (the glow multiplier, at night when night_only), day_emission (night_only's glow by
// day, default = emission), glow 0 (the ground pool's strength), glow_radius 1.6. The night is GPU-side for the glow
// and the pool (kitbash_night) and per frame for a night_only KitLight's energy.
void KitLibrary::apply_light(Node3D *node, const Dictionary &light) {
    if (node == nullptr) return;
    for (const char *name : {LIGHT, POOL}) {
        if (Node *old = node->get_node_or_null(NodePath(name))) {
            node->remove_child(old);
            old->queue_free();
        }
    }
    if (light.is_empty()) {
        set_kit_param(node, "kit_glow", 1.0);
        set_kit_param(node, "kit_glow_day", -1.0);
        return;
    }
    const bool night_only = bool(light.get("night_only", false));
    const double emission = double(light.get("emission", 1.0));
    set_kit_param(node, "kit_glow", emission);
    set_kit_param(node, "kit_glow_day", night_only ? double(light.get("day_emission", emission)) : -1.0);

    std::vector<MeshInstance3D *> found;
    meshes(node, found);
    AABB box;
    for (size_t i = 0; i < found.size(); i++) {
        const AABB local = relative(found[i], node).xform(found[i]->get_aabb());
        box = i == 0 ? local : box.merge(local);
    }
    Vector3 spot(box.get_center().x, double(light.get("height", 1.0)), box.get_center().z);
    const Variant at_v = light.get("at", Variant());
    if (at_v.get_type() == Variant::ARRAY && Array(at_v).size() == 3) {
        const Array at = at_v;
        spot = Vector3(double(at[0]), double(at[1]), double(at[2]));
    } else if (at_v.get_type() == Variant::VECTOR3) {
        spot = at_v;
    }
    const Color colour = colour_of(light.get("color", Variant()));
    const double energy = double(light.get("energy", 0.0));
    if (energy > 0.0) {
        KitLight *omni = memnew(KitLight);
        omni->set_name(LIGHT);
        omni->set_shadow(false);
        omni->set_color(colour);
        omni->set_param(Light3D::PARAM_RANGE, double(light.get("range", 4.0)));
        omni->set_position(spot);
        node->add_child(omni);
        const Vector3 seed = node->is_inside_tree() ? node->get_global_position() : node->get_position();
        omni->setup(energy, double(light.get("flicker", 0.0)), night_only, seed);
    }
    const double glow = double(light.get("glow", 0.0));
    if (glow > 0.0 && pool_.is_valid()) {
        MeshInstance3D *pool = memnew(MeshInstance3D);
        pool->set_name(POOL);
        Ref<PlaneMesh> quad;
        quad.instantiate();
        const double radius = double(light.get("glow_radius", 1.6));
        quad->set_size(Vector2(radius, radius) * 2.0);
        pool->set_mesh(quad);
        pool->set_material_override(pool_);
        pool->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
        pool->set_position(Vector3(spot.x, 0.03, spot.z));
        pool->set_instance_shader_parameter("pool_color", colour);
        pool->set_instance_shader_parameter("pool_strength", glow);
        pool->set_instance_shader_parameter("pool_night", night_only ? 1.0 : 0.0);
        node->add_child(pool);
    }
}

void KitLibrary::_bind_methods() {
    BIND_CONSTANT(LAYER);
    BIND_CONSTANT(MAX_LAYERS);
    ClassDB::bind_method(D_METHOD("load", "data_dirs"), &KitLibrary::load);
    ClassDB::bind_method(D_METHOD("material_count"), &KitLibrary::material_count);
    ClassDB::bind_method(D_METHOD("layer_of", "id"), &KitLibrary::layer_of);
    ClassDB::bind_method(D_METHOD("material_ids"), &KitLibrary::material_ids);
    ClassDB::bind_method(D_METHOD("material_info", "id"), &KitLibrary::material_info);
    ClassDB::bind_method(D_METHOD("albedo_array"), &KitLibrary::albedo_array);
    ClassDB::bind_method(D_METHOD("normal_array"), &KitLibrary::normal_array);
    ClassDB::bind_method(D_METHOD("layer_data"), &KitLibrary::layer_data);
    ClassDB::bind_method(D_METHOD("shared_material"), &KitLibrary::shared_material);
    ClassDB::bind_method(D_METHOD("glass_material"), &KitLibrary::glass_material);
    ClassDB::bind_method(D_METHOD("instantiate", "glb_path"), &KitLibrary::instantiate);
    ClassDB::bind_method(D_METHOD("clear_cache"), &KitLibrary::clear_cache);
    ClassDB::bind_method(D_METHOD("request", "glb_path"), &KitLibrary::request);
    ClassDB::bind_method(D_METHOD("is_ready", "glb_path"), &KitLibrary::is_ready);
    ClassDB::bind_method(D_METHOD("set_swap", "node", "pairs"), &KitLibrary::set_swap);
    ClassDB::bind_method(D_METHOD("swap_vector", "pairs"), &KitLibrary::swap_vector);
    ClassDB::bind_method(D_METHOD("apply_light", "node", "light"), &KitLibrary::apply_light);
    ClassDB::bind_static_method("KitLibrary", D_METHOD("set_night", "night"), &KitLibrary::set_night);
    ClassDB::bind_static_method("KitLibrary", D_METHOD("get_night"), &KitLibrary::get_night);
}

} // namespace kitbash_godot
