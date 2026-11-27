#include "kit_runtime_check.hpp"

#include "kit_builder.hpp"
#include "kit_library.hpp"

#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <vector>

namespace kitbash_godot {

namespace {
int g_passed = 0, g_failed = 0;

void check(bool ok, const String &what) {
    if (ok) { ++g_passed; return; }
    ++g_failed;
    UtilityFunctions::print("kit_runtime_check: FAIL ", what);
}

void meshes(Node *n, std::vector<MeshInstance3D *> &out) {
    if (auto *mi = Object::cast_to<MeshInstance3D>(n); mi != nullptr && mi->get_mesh().is_valid()) out.push_back(mi);
    for (int i = 0; i < n->get_child_count(); i++) meshes(n->get_child(i), out);
}
} // namespace

// User args (after `--`): `--data <dir>` (repeatable, in override order), `--out <dir>` (where the built GLBs go).
void KitRuntimeCheck::_ready() {
    if (Engine::get_singleton()->is_editor_hint()) return;
    PackedStringArray dirs;
    String out_dir;
    const PackedStringArray args = OS::get_singleton()->get_cmdline_user_args();
    for (int i = 0; i + 1 < args.size(); i++) {
        if (args[i] == "--data") dirs.append(args[++i]);
        else if (args[i] == "--out") out_dir = args[++i];
    }
    run(dirs, out_dir);
    UtilityFunctions::print(vformat("kit_runtime_check: RESULT: %s (%d passed, %d failed)",
                                    g_failed == 0 && g_passed > 0 ? "OK" : "FAIL", g_passed, g_failed));
    get_tree()->quit(g_failed == 0 && g_passed > 0 ? 0 : 1);
}

void KitRuntimeCheck::run(const PackedStringArray &dirs, const String &out_dir) {
    check(dirs.size() > 0 && !out_dir.is_empty(), "user args name --data dirs and --out");
    if (dirs.is_empty() || out_dir.is_empty()) return;

    Ref<KitLibrary> lib;
    lib.instantiate();
    check(lib->load(dirs), "KitLibrary.load(" + String(", ").join(dirs) + ")");
    check(!lib->load(PackedStringArray({"/nonexistent/kitbash"})), "load of a missing dir fails, without a crash");
    if (!lib->load(dirs)) return;

    const PackedStringArray ids = lib->material_ids();
    int human = 0, human_png = 0;
    for (const String &id : ids) {
        if (!id.begins_with("human:")) continue;
        human++;
        const String img = lib->material_info(id).get("image", "");
        if (img.ends_with(".png")) human_png++;
    }
    check(human == 11, vformat("11 human:* materials (got %d)", human));
    check(human_png == 11, vformat("all 11 human:* layers come from their PNG (got %d)", human_png));
    check(lib->material_count() == ids.size() && lib->material_count() > 11, "material_count() covers every id");
    check(lib->albedo_array().is_valid() && lib->albedo_array()->get_layers() == lib->material_count(),
          "ONE Texture2DArray, one layer per material");
    for (int64_t k = 0; k < ids.size(); k++) {
        if (lib->layer_of(ids[k]) != k) { check(false, "layer_of(" + ids[k] + ") is its index"); break; }
    }
    check(lib->layer_of("nope:nothing") == -1, "an unknown id has no layer");
    check(lib->shared_material().is_valid() && lib->glass_material().is_valid(), "shared + glass materials exist");
    // Under a real renderer the shader compiled: its uniforms are listed (the dummy headless renderer lists none).
    if (DisplayServer::get_singleton()->get_name() != "headless") {
        const Ref<Shader> s = lib->shared_material()->get_shader();
        check(s.is_valid() && s->get_shader_uniform_list().size() >= 3, "kit_surface shader compiled");
        const Ref<Shader> g = lib->glass_material()->get_shader();
        check(g.is_valid() && g->get_shader_uniform_list().size() >= 5, "kit_surface_glass shader compiled");
    }

    Ref<KitBuilder> builder;
    builder.instantiate();
    check(builder->open(dirs), "KitBuilder.open: " + builder->last_error());
    // A wall, a kit with a named part ("orb") and a kit with glass.
    struct Kit { const char *id; const char *node; bool glass; };
    const Kit kits[] = {{"core:wood_wall", nullptr, false}, {"core:arcane_pedestal", "orb", false},
                        {"core:brass_glass_wall", nullptr, true}};
    const int64_t count = lib->material_count();
    for (const Kit &k : kits) {
        const String id = k.id;
        const PackedStringArray styles = builder->style_ids();
        const String style = builder->needs_style(id) && !styles.is_empty() ? styles[0] : String();
        const Dictionary built = builder->build(id, style, out_dir);
        check(!built.is_empty(), "build " + id + ": " + builder->last_error());
        if (built.is_empty()) continue;
        const String path = built.values()[0];
        Node3D *model = lib->instantiate(path);
        check(model != nullptr, "instantiate " + path);
        if (model == nullptr) continue;
        std::vector<MeshInstance3D *> found;
        meshes(model, found);
        int shared = 0, glass = 0, other = 0, bad_uv2 = 0, verts = 0;
        bool has_node = k.node == nullptr;
        for (MeshInstance3D *mi : found) {
            if (k.node != nullptr && String(mi->get_name()) == k.node) has_node = true;
            const Ref<Mesh> m = mi->get_mesh();
            for (int s = 0; s < m->get_surface_count(); s++) {
                const Ref<Material> mat = m->surface_get_material(s);
                const bool is_shared = mat == lib->shared_material(), is_glass = mat == lib->glass_material();
                if (mi->get_name() == StringName("kit")) shared += is_shared, glass += is_glass;
                if (!is_shared && !is_glass) { other++; continue; }
                const PackedVector2Array uv2 = m->surface_get_arrays(s)[Mesh::ARRAY_TEX_UV2];
                const PackedVector3Array v = m->surface_get_arrays(s)[Mesh::ARRAY_VERTEX];
                if (uv2.size() != v.size()) bad_uv2 += v.size();
                for (const Vector2 &u : uv2) {
                    verts++;
                    if (u.x < 0 || u.x >= count || std::floor(u.x) != u.x) bad_uv2++;
                }
            }
        }
        check(shared == 1, vformat("%s: the main mesh has exactly one surface on the shared material (got %d)", id, shared));
        check(glass == (k.glass ? 1 : 0), vformat("%s: %d glass surface(s) (got %d)", id, k.glass ? 1 : 0, glass));
        check(other == 0, vformat("%s: no surface kept its own material (got %d)", id, other));
        check(verts > 0 && bad_uv2 == 0, vformat("%s: every vertex's UV2.x is a layer (%d of %d bad)", id, bad_uv2, verts));
        check(has_node, id + String(": the named part is its own child mesh"));

        Node3D *again = lib->instantiate(path);   // cached: the same converted mesh, not a second decode
        std::vector<MeshInstance3D *> found2;
        if (again != nullptr) meshes(again, found2);
        check(found2.size() == found.size() && !found.empty() && found2[0]->get_mesh() == found[0]->get_mesh(),
              id + String(": a second instance shares the cached mesh"));
        if (again != nullptr) memdelete(again);

        if (k.id == kits[0].id) {
            const String a = ids[0], b = ids[1];
            lib->set_swap(model, PackedStringArray({a, b, "nope:x", b}));
            const Vector4 sw = found[0]->get_instance_shader_parameter("kit_swap");
            check(sw == Vector4(0, 1, -1, -1), "set_swap: (from, to) layers, an unknown pair skipped");
            Dictionary light;
            light["energy"] = 1.5;
            light["night_only"] = true;
            light["emission"] = 3.0;
            light["day_emission"] = 0.0;
            light["glow"] = 0.6;
            light["flicker"] = 0.3;
            light["color"] = "#ffcc88";
            KitLibrary::set_night(0.0);
            lib->apply_light(model, light);
            auto *omni = Object::cast_to<KitLight>(model->get_node_or_null(NodePath("KitLight")));
            check(omni != nullptr && model->get_node_or_null(NodePath("KitLightPool")) != nullptr,
                  "apply_light adds a KitLight and a ground pool");
            check(double(found[0]->get_instance_shader_parameter("kit_glow")) == 3.0 &&
                      double(found[0]->get_instance_shader_parameter("kit_glow_day")) == 0.0,
                  "apply_light sets kit_glow / kit_glow_day");
            check(omni != nullptr && omni->get_param(Light3D::PARAM_ENERGY) == 0.0, "a night_only lamp is dark by day");
            KitLibrary::set_night(1.0);
            if (omni != nullptr) omni->_process(0.0);
            check(omni != nullptr && omni->get_param(Light3D::PARAM_ENERGY) > 0.0, "... and lit at night");
            check(KitLibrary::get_night() == 1.0, "get_night");
            KitLibrary::set_night(0.0);
        }
        memdelete(model);
    }
    check(lib->instantiate(out_dir + String("/no_such.glb")) == nullptr, "a missing GLB instantiates null, without a crash");
}

void KitRuntimeCheck::_bind_methods() {}

} // namespace kitbash_godot
