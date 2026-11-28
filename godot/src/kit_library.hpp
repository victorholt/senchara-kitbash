// kit_library.hpp -- the Godot runtime of the kitbash library (docs/runtime.md). Ported from senchara's KitSurface,
// VisualLoader and StructureLight (an engine module there; a GDExtension here, with its shaders embedded as code so a
// game ships no .gdshader files).
//
// KitLibrary (RefCounted): load(data_dirs) packs EVERY kit material of the catalog into ONE Texture2DArray (one 512x512
// RGBA8 layer each: its PNG, tinted, or a swatch of its `tint`) and makes the ONE ShaderMaterial every kit model draws
// with (plus its glass twin for materials with `opacity` < 1). instantiate(glb) loads a kit GLB once (cached by path),
// merges the surfaces tagged `extras.kit_material` into one surface whose UV2.x is the layer, and returns a copy.
// Main thread only, except prepare() and prepare_model() (below), which run on any thread.
#pragma once
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/classes/omni_light3d.hpp>
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/classes/shader_material.hpp>
#include <godot_cpp/classes/texture2d.hpp>
#include <godot_cpp/classes/texture2d_array.hpp>
#include <godot_cpp/templates/hash_map.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>
#include <godot_cpp/variant/typed_array.hpp>

#include <memory>
#include <mutex>
#include <vector>

namespace kitbash_godot {
using namespace godot;

/// A lamp's OmniLight3D (senchara's StructureLightFlicker): energy x the night (when night_only) x a flicker wobble.
class KitLight : public OmniLight3D {
    GDCLASS(KitLight, OmniLight3D)
public:
    void setup(double energy, double flicker, bool night_only, Vector3 seed_pos);
    void _process(double delta) override;
    static double wobble(double t, double phase);   // -1..1, three incommensurate sines (no RNG)

protected:
    static void _bind_methods();

private:
    void update_energy();
    double base_energy_ = 0, flicker_ = 0, phase_ = 0;
    bool night_only_ = false;
};

class KitLibrary : public RefCounted {
    GDCLASS(KitLibrary, RefCounted)
public:
    static constexpr int LAYER = 512;
    static constexpr int MAX_LAYERS = 2048;   // a Texture2DArray's layer limit on common GPUs (Vulkan/Metal: 2048)

    ~KitLibrary() override;
    bool load(const PackedStringArray &data_dirs);   // finish(*prepare(data_dirs))
    /// load() in two halves, for a host that loads off the main thread (the kit app): prepare() reads and decodes
    /// every material image (Images only: no RenderingServer, no scene, safe on any thread); finish() uploads them and
    /// makes the materials (main thread). `ok` false = prepare() already printed why.
    struct Prepared {
        bool ok = false;
        TypedArray<Image> images, normals;
        PackedFloat32Array glow, rough, soft, opacity;
        PackedStringArray ids;
        HashMap<String, int64_t> layers;
        HashMap<String, Dictionary> info;
    };
    static std::shared_ptr<Prepared> prepare(const PackedStringArray &data_dirs);
    bool finish(const Prepared &p);
    int64_t material_count() const { return ids_.size(); }
    int64_t layer_of(const String &id) const;
    PackedStringArray material_ids() const { return ids_; }
    /// { layer, image (the PNG actually loaded, "" = a tint swatch), tint, roughness, emission, opacity, soft,
    /// normal_image (the PNG loaded, "" = derived from the albedo), normal_strength }.
    Dictionary material_info(const String &id) const;
    Ref<Texture2DArray> albedo_array() const { return albedo_; }
    /// One RG8 tangent-space normal layer per albedo layer (same order): `normal_image`, or derived from the albedo.
    Ref<Texture2DArray> normal_array() const { return normal_; }
    /// count x 1 RGBAF: per layer (emission, roughness, opacity, soft), the shaders' per-layer values.
    Ref<Texture2D> layer_data() const { return data_; }
    Ref<ShaderMaterial> shared_material() const { return material_; }
    Ref<ShaderMaterial> glass_material() const { return glass_; }
    /// A fresh copy of the kit model at `glb_path` (absolute, or res://); null (and a printerr) when it cannot load.
    /// Cached: decoded once per path. A path request()ed is finished from its prepared arrays (waiting for its worker
    /// if it is still reading); any other is decoded here with GLTFDocument.
    Node3D *instantiate(const String &glb_path);
    void clear_cache();   // also waits for the requests still reading

    /// A kit model read and converted off the main thread: prepare_model (any thread, once load() is done; not while
    /// load() runs) reads the GLB itself -- the subset core/glb_writer writes -- and merges its surfaces into arrays;
    /// finish_model (main thread) makes the meshes and nodes, caches the model and returns a copy. A file outside that
    /// subset (rotated nodes, textures, untagged or unknown materials, ...) comes back `fallback`: finish_model then
    /// decodes it the instantiate() way, on the main thread.
    struct PreparedModel {
        struct Surface {
            PackedVector3Array v, n;
            PackedVector2Array u, u2;
            PackedColorArray c;
            PackedInt32Array i;
            bool glass = false;
        };
        struct Node {
            String name;
            Vector3 at;
            int parent = -1;   // index into nodes; -1 = under the root
            bool mesh = false;
            std::vector<Surface> surfaces;   // solid, then glass
        };
        String path, root, error;   // root: the scene root's name (the file's, as GLTFDocument names it)
        bool fallback = false;
        std::vector<Node> nodes;    // parents before children
    };
    std::shared_ptr<PreparedModel> prepare_model(const String &glb_path) const;
    Node3D *finish_model(const std::shared_ptr<PreparedModel> &prepared);
    /// GDScript's async API: request() runs prepare_model on a WorkerThreadPool thread (a cached or pending path is a
    /// no-op); is_ready() says the next instantiate() of that path costs only finish_model (or a copy).
    void request(const String &glb_path);
    bool is_ready(const String &glb_path);
    /// Per instance: draw layer `to` where the model has layer `from`, two pairs at most: ["from", "to", ...] kit
    /// material ids. Empty clears it; a pair with an unknown id is skipped.
    void set_swap(Node *node, const PackedStringArray &pairs) const;
    Vector4 swap_vector(const PackedStringArray &pairs) const;
    /// A lamp on a kit model (senchara's StructureLight row, docs/runtime.md): an empty dictionary removes it.
    void apply_light(Node3D *node, const Dictionary &light);
    /// The night (0 day .. 1 night): the `kitbash_night` global shader parameter and every night_only KitLight.
    static void set_night(double night);
    static double get_night();

protected:
    static void _bind_methods();

private:
    void convert(Node *node, const String &path);
    Node3D *decode(const String &glb_path);   // the GLTFDocument path: decode, convert, cache; -> the template
    Node3D *cached(const String &glb_path);
    static void request_task(void *job);
    void set_kit_param(Node *node, const StringName &name, const Variant &value) const;
    bool uses_kit(MeshInstance3D *mi) const;

    PackedStringArray ids_;                 // layer order
    HashMap<String, int64_t> layers_;
    HashMap<String, Dictionary> info_;
    PackedFloat32Array opacity_;            // per layer
    Ref<Texture2DArray> albedo_, normal_;
    Ref<Texture2D> data_;
    Ref<ShaderMaterial> material_, glass_, pool_;
    HashMap<String, Node3D *> templates_;   // path -> the converted model, never in the tree
    HashMap<String, bool> warned_;
    struct Pending { int64_t task = -1; std::shared_ptr<PreparedModel> result; };
    HashMap<String, Pending> pending_;      // request()ed paths not yet finished
    std::mutex mutex_;                      // templates_ and pending_ (workers write pending_ results)
};

} // namespace kitbash_godot
