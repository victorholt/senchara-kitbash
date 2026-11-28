#include "kit_runtime_check.hpp"

#include "kit_builder.hpp"
#include "kit_library.hpp"

#include "core/glb_writer.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/display_server.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/shader.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <thread>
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

// The largest differences between two models' meshes, and the first structural one ("" = the same tree, names,
// transforms, surface count, materials, indices and layers; the attributes are compared by size of difference: the
// GLTFDocument path quantises positions, normals and UVs on import, our reader does not).
struct Diff { String structure; double v = 0, n = 0, u = 0, c = 0; };
void diff(Node *a, Node *b, Diff &d) {
    if (!d.structure.is_empty()) return;
    if (a->get_class() != b->get_class() || a->get_name() != b->get_name() || a->get_child_count() != b->get_child_count()) {
        d.structure = "node " + String(a->get_name()) + " vs " + String(b->get_name());
        return;
    }
    auto *na = Object::cast_to<Node3D>(a), *nb = Object::cast_to<Node3D>(b);
    if (na && nb && !na->get_transform().is_equal_approx(nb->get_transform())) d.structure = String(a->get_name()) + ": transform";
    auto *ma = Object::cast_to<MeshInstance3D>(a), *mb = Object::cast_to<MeshInstance3D>(b);
    if (ma && mb) {
        const Ref<Mesh> x = ma->get_mesh(), y = mb->get_mesh();
        if (x->get_surface_count() != y->get_surface_count()) d.structure = String(a->get_name()) + ": surface count";
        for (int s = 0; d.structure.is_empty() && s < x->get_surface_count(); s++) {
            if (x->surface_get_material(s) != y->surface_get_material(s)) { d.structure = String(a->get_name()) + ": material"; break; }
            const Array p = x->surface_get_arrays(s), q = y->surface_get_arrays(s);
            const PackedVector3Array pv = p[Mesh::ARRAY_VERTEX], qv = q[Mesh::ARRAY_VERTEX], pn = p[Mesh::ARRAY_NORMAL], qn = q[Mesh::ARRAY_NORMAL];
            const PackedVector2Array pu = p[Mesh::ARRAY_TEX_UV], qu = q[Mesh::ARRAY_TEX_UV], p2 = p[Mesh::ARRAY_TEX_UV2], q2 = q[Mesh::ARRAY_TEX_UV2];
            const PackedColorArray pc = p[Mesh::ARRAY_COLOR], qc = q[Mesh::ARRAY_COLOR];
            const PackedInt32Array pi = p[Mesh::ARRAY_INDEX], qi = q[Mesh::ARRAY_INDEX];
            if (pv.size() != qv.size() || pn.size() != qn.size() || pu.size() != qu.size() || pc.size() != qc.size() || p2 != q2 || pi != qi) {
                d.structure = String(a->get_name()) + vformat(": arrays (%d vs %d vertices, layers %s, indices %s)", pv.size(), qv.size(),
                                                              p2 == q2 ? "same" : "differ", pi == qi ? "same" : "differ");
                break;
            }
            for (int64_t k = 0; k < pv.size(); k++) d.v = std::max(d.v, double((pv[k] - qv[k]).length()));
            for (int64_t k = 0; k < pn.size(); k++) d.n = std::max(d.n, double((pn[k] - qn[k]).length()));
            for (int64_t k = 0; k < pu.size(); k++) d.u = std::max(d.u, double((pu[k] - qu[k]).length()));
            for (int64_t k = 0; k < pc.size(); k++)
                d.c = std::max(d.c, double(std::max({std::fabs(pc[k].r - qc[k].r), std::fabs(pc[k].a - qc[k].a)})));
        }
    }
    for (int i = 0; d.structure.is_empty() && i < a->get_child_count(); i++) diff(a->get_child(i), b->get_child(i), d);
}
double ms_since(uint64_t t0) { return double(Time::get_singleton()->get_ticks_usec() - t0) / 1000.0; }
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
        else if (args[i] == "--glbs") glbs_ = args[++i];
    }
    run(dirs, out_dir);
    if (!out_dir.is_empty()) many_layers(out_dir);
    if (view_ == nullptr) finish();   // else _process finishes after the frames are drawn
}

void KitRuntimeCheck::finish() {
    UtilityFunctions::print(vformat("kit_runtime_check: RESULT: %s (%d passed, %d failed)",
                                    g_failed == 0 && g_passed > 0 ? "OK" : "FAIL", g_passed, g_failed));
    get_tree()->quit(g_failed == 0 && g_passed > 0 ? 0 : 1);
}

void KitRuntimeCheck::_process(double) {
    if (view_ == nullptr || ++frames_ < 12) return;   // textures upload and the shader compiles first
    const Ref<Image> img = view_->get_texture()->get_image();
    const Color c = img.is_valid() ? img->get_pixel(img->get_width() / 2, img->get_height() / 2) : Color();
    UtilityFunctions::print("kit_runtime_check: layer 150 drawn as ", c);
    check(c.r > 0.5f && c.r > 2.0f * c.g && c.r > 2.0f * c.b,
          "layer 150 draws its own red albedo and emission (a wrong layer is green and unlit)");
    view_ = nullptr;
    set_process(false);
    finish();
}

// 200 materials (every one green, but t:m150 red with emission 4) in a scratch data dir, and a quad on t:m150 written by
// the core GLB writer with a known bake (ao 0.25, sky 0.75).
void KitRuntimeCheck::many_layers(const String &out_dir) {
    const String root = out_dir + String("/many");
    DirAccess::make_dir_recursive_absolute(root + String("/kit_materials"));
    for (int i = 0; i < 200; i++) {
        const String id = vformat("t:m%03d", i);
        Ref<FileAccess> f = FileAccess::open(root + vformat("/kit_materials/m%03d.json", i), FileAccess::WRITE);
        if (f.is_null()) { check(false, "write " + root); return; }
        f->store_string(vformat(R"({"format": "kit_material", "version": 1, "id": "%s", "tint": "%s", "emission": %d,
            "recipe": {"nodes": {}, "output": {}}})", id, i == 150 ? "#ff0000" : "#00ff00", i == 150 ? 4 : 0));
    }
    Ref<KitLibrary> lib;
    lib.instantiate();
    check(lib->load(PackedStringArray({root})), "KitLibrary.load of 200 materials");
    check(lib->material_count() == 200 && lib->layer_of("t:m150") == 150, "200 layers; t:m150 is layer 150");
    check(lib->normal_array().is_valid() && lib->normal_array()->get_layers() == lib->albedo_array()->get_layers(),
          "the normal array has one layer per albedo layer");
    const Ref<Image> data = lib->layer_data().is_valid() ? lib->layer_data()->get_image() : Ref<Image>();
    check(data.is_valid() && data->get_width() == 200 && data->get_pixel(150, 0).r == 4.0f &&
              data->get_pixel(149, 0).r == 0.0f && std::fabs(data->get_pixel(150, 0).g - 0.85f) < 1e-6f,
          "layer_data: one texel per layer, layer 150's emission 4 and roughness 0.85");

    kitbash::MeshData quad;
    quad.kit_id = "t:quad";
    quad.variant = "base";
    kitbash::Surface s;
    s.material = "t:m150";
    s.positions = {-1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0};
    s.normals = {0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    s.uvs = {0, 1, 1, 1, 1, 0, 0, 0};
    s.indices = {0, 1, 2, 0, 2, 3};
    s.ao = {0.25f, 0.25f, 0.25f, 0.25f};
    s.sky = {0.75f, 0.75f, 0.75f, 0.75f};
    quad.surfaces.push_back(s);
    const String glb = root + String("/quad.glb");
    check(bool(kitbash::write_glb_file(quad, glb.utf8().get_data())), "write the quad GLB");
    Node3D *model = lib->instantiate(glb);
    check(model != nullptr, "instantiate the quad");
    if (model == nullptr) return;
    std::vector<MeshInstance3D *> found;
    meshes(model, found);
    const Array arrays = found.empty() ? Array() : found[0]->get_mesh()->surface_get_arrays(0);
    const PackedColorArray col = arrays.is_empty() ? PackedColorArray() : PackedColorArray(arrays[Mesh::ARRAY_COLOR]);
    const PackedVector2Array uv2 = arrays.is_empty() ? PackedVector2Array() : PackedVector2Array(arrays[Mesh::ARRAY_TEX_UV2]);
    check(uv2.size() == 4 && uv2[0].x == 150.0f, "the quad's UV2.x is layer 150");
    check(col.size() == 4 && std::fabs(col[0].r - 0.25f) < 0.01f && std::fabs(col[0].a - 0.75f) < 0.01f,
          vformat("COLOR_0 reaches the merged mesh as written: (ao, sky) = (%f, %f), want (0.25, 0.75)",
                  col.is_empty() ? -1.0 : col[0].r, col.is_empty() ? -1.0 : col[0].a));
    if (DisplayServer::get_singleton()->get_name() == "headless") { memdelete(model); return; }
    view_ = memnew(SubViewport);
    view_->set_size(Vector2i(64, 64));
    view_->set_use_own_world_3d(true);
    view_->set_update_mode(SubViewport::UPDATE_ALWAYS);
    add_child(view_);
    view_->add_child(model);
    Camera3D *cam = memnew(Camera3D);
    view_->add_child(cam);
    cam->set_position(Vector3(0, 0, 2));
    cam->make_current();
    set_process(true);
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
    check(human >= 11, vformat("at least 11 human:* materials (got %d)", human));
    check(human_png == human, vformat("every human:* layer comes from its PNG (%d of %d)", human_png, human));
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
        check(g.is_valid() && g->get_shader_uniform_list().size() >= 2, "kit_surface_glass shader compiled");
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
        built_.append(path);
    }
    check(lib->instantiate(out_dir + String("/no_such.glb")) == nullptr, "a missing GLB instantiates null, without a crash");
    async_models(lib, out_dir);
}

// The async model API against the sync one: 50 models (Tapestry's built kits under --glbs, else the kits built above
// copied under 50 names), prepared on WorkerThreadPool threads (request) and on 8 plain threads (prepare_model), give
// the same meshes as instantiate()'s GLTFDocument path; and each one's main-thread cost before and after.
void KitRuntimeCheck::async_models(const Ref<KitLibrary> &lib, const String &out_dir) {
    PackedStringArray paths;
    if (!glbs_.is_empty()) {
        PackedStringArray files = DirAccess::get_files_at(glbs_);
        files.sort();
        for (const String &f : files) if (f.ends_with(".glb") && paths.size() < 50) paths.append(glbs_.path_join(f));
    }
    if (paths.size() < 50 && !built_.is_empty()) {
        paths.clear();
        DirAccess::make_dir_recursive_absolute(out_dir.path_join("fifty"));
        for (int i = 0; i < 50; i++) {
            const String to = out_dir.path_join("fifty").path_join(vformat("m%02d.glb", i));
            DirAccess::copy_absolute(built_[i % built_.size()], to);
            paths.append(to);
        }
    }
    check(paths.size() == 50, vformat("50 models to load (got %d)", paths.size()));
    if (paths.size() != 50) return;
    std::vector<Node3D *> sync(50, nullptr);
    std::vector<double> before, after;
    lib->clear_cache();
    for (int i = 0; i < 50; i++) {
        const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
        sync[size_t(i)] = lib->instantiate(paths[i]);
        before.push_back(ms_since(t0));
    }
    auto compare = [&](const char *how, std::vector<Node3D *> &got) {
        Diff worst;
        int bad = 0;
        String first;
        for (int i = 0; i < 50; i++) {
            if (sync[size_t(i)] == nullptr || got[size_t(i)] == nullptr) { bad++; continue; }
            Diff d;
            diff(sync[size_t(i)], got[size_t(i)], d);
            if (!d.structure.is_empty()) { if (first.is_empty()) first = paths[i].get_file() + ": " + d.structure; bad++; }
            worst.v = std::max(worst.v, d.v), worst.n = std::max(worst.n, d.n), worst.u = std::max(worst.u, d.u), worst.c = std::max(worst.c, d.c);
            memdelete(got[size_t(i)]);
            got[size_t(i)] = nullptr;
        }
        UtilityFunctions::print(vformat("kit_runtime_check: %s vs sync: %d of 50 differ in structure; largest attribute differences:"
                                        " position %.6f, normal %.6f, uv %.6f, colour %.6f", how, bad, worst.v, worst.n, worst.u, worst.c));
        check(bad == 0, String(how) + ": the same nodes, transforms, surfaces, materials, indices and layers as the sync path" +
                            (first.is_empty() ? String() : ": " + first));
        // the sync path's import quantises positions to 16 bits over the mesh's box and normals octahedrally (a few mm
        // on a 20 m kit, a few thousandths of a unit normal); colours (the bake) arrive as written
        check(worst.v < 2e-3 && worst.n < 2e-2 && worst.u < 2e-3 && worst.c < 1e-6,
              String(how) + ": the attributes match the sync path's to within its import quantisation");
    };
    // request(): WorkerThreadPool threads read; instantiate() on the main thread finishes
    lib->clear_cache();
    for (const String &p : paths) lib->request(p);
    const uint64_t wait0 = Time::get_singleton()->get_ticks_usec();
    bool ready = false;
    while (!ready && ms_since(wait0) < 60000) {
        ready = true;
        for (const String &p : paths) ready = ready && lib->is_ready(p);
        if (!ready) OS::get_singleton()->delay_usec(500);
    }
    check(ready, "every requested model is ready within a minute");
    std::vector<Node3D *> got(50, nullptr);
    for (int i = 0; i < 50; i++) {
        const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
        got[size_t(i)] = lib->instantiate(paths[i]);
        after.push_back(ms_since(t0));
    }
    compare("request()", got);
    // prepare_model() from 8 plain threads at once, finish_model() here
    lib->clear_cache();
    std::vector<std::shared_ptr<KitLibrary::PreparedModel>> prep(50);
    std::vector<std::thread> workers;
    for (int w = 0; w < 8; w++)
        workers.emplace_back([&, w] { for (int i = w; i < 50; i += 8) prep[size_t(i)] = lib->prepare_model(paths[i]); });
    for (std::thread &t : workers) t.join();
    int fallback = 0;
    for (int i = 0; i < 50; i++) {
        fallback += prep[size_t(i)] && prep[size_t(i)]->fallback;
        got[size_t(i)] = lib->finish_model(prep[size_t(i)]);
    }
    check(fallback == 0, vformat("our reader covers every built kit (%d of 50 fell back to GLTFDocument)", fallback));
    compare("prepare_model() x 8 threads", got);
    for (Node3D *n : sync) if (n != nullptr) memdelete(n);
    // the main thread's cost per model: instantiate() decoding with GLTFDocument, against finishing a prepared one
    auto stats = [](std::vector<double> v) {
        std::sort(v.begin(), v.end());
        double sum = 0;
        for (double x : v) sum += x;
        return vformat("mean %.2f ms, median %.2f, max %.2f", sum / double(v.size()), v[v.size() / 2], v.back());
    };
    UtilityFunctions::print("kit_runtime_check: main thread per model -- sync instantiate(): ", stats(before),
                            "; after request(): ", stats(after));
    double sb = 0, sa = 0;
    for (double x : before) sb += x;
    for (double x : after) sa += x;
    check(sa < sb, "finishing a requested model costs the main thread less than decoding it");
    // a fallback still loads: a GLB outside the reader's subset (a node with a rotation) comes out as the sync path's
    lib->clear_cache();
    const PackedByteArray src = FileAccess::get_file_as_bytes(built_[0]);
    const uint32_t jlen = src.size() > 20 ? src.decode_u32(12) : 0;
    std::string js(reinterpret_cast<const char *>(src.ptr()) + 20, jlen);
    const size_t at = js.rfind("\"name\":\"kit\"");   // the node (the mesh of that name comes first)
    check(at != std::string::npos, "the built GLB names its main node kit");
    if (at == std::string::npos) return;
    js.insert(at + 12, ",\"rotation\":[0,0,0,1]");
    while (js.size() % 4) js.push_back(' ');
    PackedByteArray planted;
    planted.resize(int64_t(20 + js.size()) + src.size() - 20 - jlen);
    std::memcpy(planted.ptrw(), src.ptr(), 12);
    planted.encode_u32(8, uint32_t(planted.size()));
    planted.encode_u32(12, uint32_t(js.size()));
    std::memcpy(planted.ptrw() + 16, src.ptr() + 16, 4);
    std::memcpy(planted.ptrw() + 20, js.data(), js.size());
    std::memcpy(planted.ptrw() + 20 + js.size(), src.ptr() + 20 + jlen, size_t(src.size()) - 20 - jlen);
    const String rotated = out_dir.path_join("rotated.glb");
    Ref<FileAccess> f = FileAccess::open(rotated, FileAccess::WRITE);
    if (f.is_valid()) { f->store_buffer(planted); f->close(); }
    const auto rp = lib->prepare_model(rotated);
    check(rp && rp->fallback, "a rotated node is outside the reader's subset: it falls back (" + (rp ? rp->error : String()) + ")");
    Node3D *fa = lib->finish_model(rp);
    lib->clear_cache();
    Node3D *fs = lib->instantiate(rotated);
    Diff fd;
    if (fa && fs) diff(fs, fa, fd);
    check(fa && fs && fd.structure.is_empty() && fd.v == 0, "... and finish_model decodes it the sync way: " + fd.structure);
    if (fa) memdelete(fa);
    if (fs) memdelete(fs);
    const auto missing = lib->prepare_model(out_dir.path_join("no_such.glb"));
    check(missing && !missing->fallback && !missing->error.is_empty() && lib->finish_model(missing) == nullptr,
          "a missing file prepares to an error and finishes null, without a crash");
    lib->clear_cache();
}

void KitRuntimeCheck::_bind_methods() {}

} // namespace kitbash_godot
