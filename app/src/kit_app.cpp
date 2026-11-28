// kit_app.cpp -- the scene, the preview (a kit or a plan), the orbit camera, the night and the scripted shots.
// Editing is kit_app_edit.cpp, the panels kit_app_ui.cpp, the MCP tools kit_app_mcp.cpp.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include "core/styles.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }

Ref<StandardMaterial3D> flat_material(bool lines) {
    Ref<StandardMaterial3D> m;
    m.instantiate();
    m->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    m->set_flag(BaseMaterial3D::FLAG_ALBEDO_FROM_VERTEX_COLOR, true);
    m->set_transparency(BaseMaterial3D::TRANSPARENCY_ALPHA);
    if (!lines) m->set_cull_mode(BaseMaterial3D::CULL_DISABLED);
    return m;
}

void line(ImmediateMesh *m, Color c, Vector3 a, Vector3 b) {
    m->surface_set_color(c);
    m->surface_add_vertex(a);
    m->surface_set_color(c);
    m->surface_add_vertex(b);
}

// 0 = the front looks toward -z, 90 = +x, 180 = +z, 270 = -x (docs/plans.md).
Vector3 facing_dir(int facing) {
    const double r = facing * Math_PI / 180.0;
    return Vector3(std::sin(r), 0, -std::cos(r));
}

void grow(Node *n, AABB &box, bool &any) {
    if (auto *mi = Object::cast_to<MeshInstance3D>(n)) {
        const AABB b = mi->get_global_transform().xform(mi->get_aabb());
        box = any ? box.merge(b) : b;
        any = true;
    }
    for (int i = 0; i < n->get_child_count(); ++i) grow(n->get_child(i), box, any);
}

Color size_color(const std::string &size) {
    if (size == "small") return Color(0.35, 0.85, 0.45);
    if (size == "medium") return Color(0.95, 0.8, 0.25);
    return Color(0.95, 0.45, 0.2);
}

Color kind_color(const std::string &kind) {
    if (kind == "seat") return Color(0.3, 0.6, 1.0);
    if (kind == "stand") return Color(0.9, 0.9, 0.9);
    if (kind == "counter") return Color(1.0, 0.6, 0.2);
    return Color(0.8, 0.4, 0.9);   // bed
}
} // namespace

Ref<Environment> stage_environment() {
    Ref<Environment> env;
    env.instantiate();
    env->set_background(Environment::BG_COLOR);
    env->set_bg_color(Color(0.11, 0.12, 0.14));
    env->set_ambient_source(Environment::AMBIENT_SOURCE_COLOR);
    env->set_ambient_light_color(Color(0.55, 0.58, 0.65));
    env->set_ambient_light_energy(0.45);
    env->set_tonemapper(Environment::TONE_MAPPER_FILMIC);
    return env;
}

DirectionalLight3D *stage_lights(Node *parent) {
    auto *key = memnew(DirectionalLight3D);
    key->set_color(Color(1.0, 0.88, 0.72));
    key->set_param(Light3D::PARAM_ENERGY, 1.4);
    key->set_shadow(true);
    key->set_rotation_degrees(Vector3(-50, -35, 0));
    parent->add_child(key);
    auto *fill = memnew(DirectionalLight3D);
    fill->set_color(Color(0.7, 0.8, 1.0));
    fill->set_param(Light3D::PARAM_ENERGY, 0.45);
    fill->set_rotation_degrees(Vector3(-25, 145, 0));
    parent->add_child(fill);
    return key;
}

void KitApp::_bind_methods() {
    ClassDB::bind_method(D_METHOD("on_command", "cmd"), &KitApp::on_command);
    ClassDB::bind_method(D_METHOD("on_night", "value"), &KitApp::on_night);
}

void KitApp::parse_args() {
    std::vector<std::string> data;
    for (const String &a : OS::get_singleton()->get_cmdline_user_args()) {
        const String key = a.get_slice("=", 0), val = a.contains("=") ? a.substr(key.length() + 1) : String();
        if (key == "--data") data.push_back(cstr(val));
        else if (key == "--shot") shot_ = val;
        else if (key == "--sheet") sheet_ = val;
        else if (key == "--concept") concept_ = val;
        else if (key == "--kit") arg_kit_ = val;
        else if (key == "--plan" || key == "--layout") arg_plan_ = val;
        else if (key == "--seed") seed_ = (uint64_t)val.to_int();
        else if (key == "--level") level_ = std::clamp((int)val.to_int(), 1, 3);
        else if (key == "--site") site_ = cstr(val);
        else if (key == "--style") style_ = val;
        else if (key == "--cache") cache_dir_ = val;
        else if (key == "--panel") panel_ = true;   // keep the panels in a shot
        else if (key == "--mcp") mcp_on_ = true;
        else if (key == "--check-drag") check_frames_ = 8;   // after the first frames: the camera and bounds are set    // serve MCP on stdin / stdout (kit_mcp.hpp)
        else if (key == "--yaw") { yaw_ = val.to_float(); has_yaw_ = true; }
        else if (key == "--pitch") { pitch_ = val.to_float(); has_pitch_ = true; }
        else if (key == "--dist") { dist_ = val.to_float(); has_dist_ = true; }
        else if (key == "--night") night_ = std::clamp(val.to_float(), 0.0, 1.0);
        else UtilityFunctions::print("kit_app: ignoring argument ", a);
    }
    if (!sheet_.is_empty()) {   // a sheet compares against concept art at a three-quarter view
        if (!has_yaw_) yaw_ = 45;
        if (!has_pitch_) pitch_ = -35;
    }
    // relative paths are from the shell's directory (Godot has already moved into the project by now)
    const String pwd = OS::get_singleton()->get_environment("PWD");
    const std::filesystem::path base = pwd.is_empty() ? std::filesystem::current_path() : std::filesystem::u8path(cstr(pwd));
    auto resolve = [&](const std::string &d) {
        if (d.empty()) return d;
        std::error_code ec;
        const auto u8 = std::filesystem::weakly_canonical(base / std::filesystem::u8path(d), ec).u8string();   // char8_t in C++20
        return ec ? d : std::string(u8.begin(), u8.end());
    };
    // the default data is the library's own core
    if (data.empty()) data.push_back(cstr(ProjectSettings::get_singleton()->globalize_path("res://../data/core")));
    for (const std::string &d : data) dirs_.push_back(resolve(d));
    for (String *s : {&shot_, &sheet_, &concept_, &cache_dir_}) *s = gstr(resolve(cstr(*s)));
    if (!site_.empty() && site_[0] != '{') {   // a file
        std::ifstream f(std::filesystem::u8path(resolve(site_)), std::ios::binary);
        std::stringstream text;
        text << f.rdbuf();
        if (!f) UtilityFunctions::printerr("kit_app: ERROR cannot read the site file ", gstr(site_));
        site_ = f ? text.str() : std::string("!");
    }
    if (cache_dir_.is_empty()) cache_dir_ = ProjectSettings::get_singleton()->globalize_path("user://kit_cache");
}

void KitApp::_ready() {
    parse_args();
    std::error_code ec;   // an earlier run's GLBs and edit overlays (both are per generation, kit_jobs.hpp)
    for (const char *sub : {"glb", "edit"}) std::filesystem::remove_all(std::filesystem::u8path(cstr(cache_dir_)) / sub, ec);
    jobs_.start(std::max(1, (int)std::thread::hardware_concurrency() - 1));
    make_scene();
    if (!reload()) failed_ = true, UtilityFunctions::printerr("kit_app: ERROR loading the data dirs: ", status_);
    set_night(night_);
    if (mcp_on_) start_mcp();
    if (panel_ || (shot_.is_empty() && sheet_.is_empty())) make_ui(), make_thumbs();
    if (!arg_plan_.is_empty()) show_plan(arg_plan_);
    else if (!arg_kit_.is_empty()) show_kit(arg_kit_);
    else if (!kits_.is_empty()) show_kit(kits_.has("core:wood_wall") ? String("core:wood_wall") : kits_[0]);
    if (!shot_.is_empty() || !sheet_.is_empty()) {
        if (!sheet_.is_empty() && (arg_kit_.is_empty() || concept_.is_empty())) {
            UtilityFunctions::printerr("kit_app: ERROR --sheet needs --kit=<id> and --concept=<image>");
            get_tree()->quit(1);
            return;
        }
        if (failed_) {
            UtilityFunctions::printerr("kit_app: ERROR no shot: ", status_);
            get_tree()->quit(1);
            return;
        }
        shot_frames_ = 12;   // a few frames so textures upload and shaders compile before the capture
    }
    refresh_ui();
}

// Duskwind's kitbash stage (senchara KitStage: environment, lights, grid): a dark backdrop, a warm key light with
// shadows and a cool fill, a dark floor with a line every 0.5 m.
void KitApp::make_scene() {
    env_ = stage_environment();
    auto *we = memnew(WorldEnvironment);
    we->set_environment(env_);
    add_child(we);

    sun_ = stage_lights(this);

    camera_ = memnew(Camera3D);
    camera_->set_fov(40);
    add_child(camera_);
    camera_->make_current();

    // the floor (KitStage::grid: 32 m square, a line every 0.5 m), stretched under a plan
    Ref<PlaneMesh> plane;
    plane.instantiate();
    plane->set_size(Vector2(32, 32));
    Ref<StandardMaterial3D> ground;
    ground.instantiate();
    ground->set_albedo(Color(0.2, 0.21, 0.23));
    ground->set_roughness(1);
    plane->set_material(ground);
    floor_ = memnew(Node3D);
    add_child(floor_);
    auto *g = memnew(MeshInstance3D);
    g->set_mesh(plane);
    g->set_position(Vector3(0, -0.005, 0));
    floor_->add_child(g);
    Ref<ImmediateMesh> grid;
    grid.instantiate();
    Ref<StandardMaterial3D> lm;   // an albedo (sRGB), as KitStage: a vertex colour would be read as linear (too bright)
    lm.instantiate();
    lm->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    lm->set_albedo(Color(0.32, 0.34, 0.38));
    grid->surface_begin(Mesh::PRIMITIVE_LINES, lm);
    const double n = 16;
    const Color c(1, 1, 1);
    for (int i = -32; i <= 32; ++i) {
        line(grid.ptr(), c, Vector3(i * 0.5, 0.002, -n), Vector3(i * 0.5, 0.002, n));
        line(grid.ptr(), c, Vector3(-n, 0.002, i * 0.5), Vector3(n, 0.002, i * 0.5));
    }
    grid->surface_end();
    auto *gi = memnew(MeshInstance3D);
    gi->set_mesh(grid);
    gi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    floor_->add_child(gi);

    content_ = memnew(Node3D);
    add_child(content_);
    selection_mesh_.instantiate();   // the selected part's box, drawn on top (kit_app_edit.cpp draw_selection)
    selection_mi_ = memnew(MeshInstance3D);
    selection_mi_->set_mesh(selection_mesh_);
    selection_mi_->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    add_child(selection_mi_);
}

bool KitApp::reload() {
    lib_.instantiate();
    lib_ready_ = false;
    PackedStringArray dirs;
    for (const std::string &d : dirs_) dirs.append(gstr(d));
    kits_ = PackedStringArray();
    styles_ = PackedStringArray();
    plans_ = kitbash::Plans();
    edit_.reset();
    auto cat = kitbash::Catalog::load(dirs_);
    if (!cat) { status(gstr(cat.error())); return false; }
    catalog_ = std::move(cat.value());
    for (auto it = docs_.begin(); it != docs_.end();)   // unsaved documents survive a re-read; clean ones re-open
        it = it->second.dirty() ? std::next(it) : docs_.erase(it);
    if (!open_builder()) return false;
    // the library's images decode on a thread; pump_builds uploads them (KitLibrary::finish) when they are in
    if (lib_load_.valid()) lib_load_.wait();
    lib_load_ = std::async(std::launch::async, [dirs] { return kitbash_godot::KitLibrary::prepare(dirs); });
    for (const auto &[id, e] : catalog_.kits) kits_.append(gstr(id));
    for (const auto &[id, e] : catalog_.styles) styles_.append(gstr(id));
    auto host = KitEditHost::open(catalog_);
    if (!host) { status("the edit host did not open: " + gstr(host.error())); return false; }
    edit_ = std::move(host.value());
    palette_ = edit_->describe();
    plans_ = kitbash::load_plans(catalog_);
    instance_of_.clear();
    for (const auto &[id, e] : catalog_.kits)   // id order: the first instance wins
        if (e.def.contains("template") && e.def["template"].is_string()) {
            const String t = gstr(e.def["template"].get<std::string>());
            if (!instance_of_.count(t)) instance_of_[t] = gstr(id);
        }
    for (const std::string &e : plans_.errors) UtilityFunctions::print("kit_app: plan refused: ", gstr(e));
    status(vformat("loaded %d kits, %d styles, %d town plans, %d room plans", kits_.size(), styles_.size(),
                   (int64_t)plans_.towns.size(), (int64_t)plans_.rooms.size()));
    want_thumbs();
    return true;
}

// The data dirs, then one overlay dir per unsaved document: `<cache>/edit/<gen>/<n>/<its mod dir>/kits/<its file>`, so
// the preview builds the edit (a later dir overrides by id) and the file on disk is untouched until Save. A new
// generation for the workers: what was built for the old one is forgotten (a late result of it is dropped).
// shortcut: one overlay dir per edit, kept until the next start; prune old generations if a session's edits pile up.
bool KitApp::open_builder() {
    std::vector<std::string> dirs = dirs_;
    const std::filesystem::path root = std::filesystem::u8path(cstr(cache_dir_)) / "edit" / std::to_string(gen_ + 1);
    std::error_code ec;
    int n = 0;
    for (const auto &[id, d] : docs_) {
        if (!d.dirty()) continue;
        const std::filesystem::path src = std::filesystem::u8path(d.file);
        const std::filesystem::path dir = root / std::to_string(n++) / src.parent_path().parent_path().filename();
        std::filesystem::create_directories(dir / "kits", ec);
        std::ofstream f(dir / "kits" / src.filename(), std::ios::binary | std::ios::trunc);
        f << canonical(d.doc);
        if (!f) { status("cannot write the preview overlay under " + cache_dir_); return false; }
        const auto u8 = dir.u8string();
        dirs.push_back(std::string(u8.begin(), u8.end()));
    }
    gen_ = jobs_.set_dirs(std::move(dirs), cstr(cache_dir_.path_join("glb")));
    built_.clear();
    pending_.clear();
    warm_.clear();
    warmed_.clear();
    if (lib_ready_) lib_->clear_cache();
    return true;
}

void KitApp::status(const String &s) {
    status_ = s;
    UtilityFunctions::print("kit_app: ", s);
}

void KitApp::request(const std::string &kit, const std::string &style, int prio) {
    const std::string key = kit + "|" + style;
    auto it = pending_.find(key);
    if (it != pending_.end() && it->second <= prio) return;
    jobs_.submit(prio, kit, style);
    pending_[key] = prio;
}

String KitApp::resolve(const String &id, String &why, String *variant, bool &pending, int prio) {
    String style;
    auto doc_it = docs_.find(id);
    auto e = catalog_.kits.find(cstr(id));
    const json *def = doc_it != docs_.end() ? &doc_it->second.doc : e != catalog_.kits.end() ? &e->second.def : nullptr;
    if (def && kitbash::needs_style(*def)) style = !style_.is_empty() ? style_ : (styles_.is_empty() ? String() : styles_[0]);
    auto it = built_.find(cstr(id) + "|" + cstr(style));
    if (it == built_.end()) {
        request(cstr(id), cstr(style), prio);
        pending = true;
        return String();
    }
    const Built &b = it->second;
    if (!b.error.is_empty()) { why = b.error; return String(); }
    if (b.path.is_empty()) {
        if (instance_of_.count(id)) return resolve(instance_of_[id], why, variant, pending, prio);   // a template
        why = "it has no outputs";
        return String();
    }
    if (!lib_ready_ || !warmed_.count(b.path)) { pending = true; return String(); }
    if (variant) *variant = b.variant;
    return b.path;
}

Node3D *KitApp::kit_model(const String &id, String &why, String *variant, bool *pending, int prio) {
    bool wait = false;
    const String path = resolve(id, why, variant, wait, prio);
    if (pending) *pending = wait;
    if (path.is_empty()) return nullptr;
    Node3D *n = lib_->instantiate(path);
    if (!n) why = "cannot load " + path;
    return n;
}

void KitApp::clear_content() {
    for (int i = content_->get_child_count() - 1; i >= 0; --i) content_->get_child(i)->queue_free();
    shown_ = String();
}

// Each frame: the library once its images are decoded; the workers' results (a late one for older dirs is dropped);
// then built GLBs into the library's cache, ~4 ms of them (at least one); then the view again once nothing it waits
// for is left.
void KitApp::pump_builds() {
    using namespace std::chrono_literals;
    if (!lib_ready_ && lib_load_.valid() && lib_load_.wait_for(0s) == std::future_status::ready) {
        if (lib_->finish(*lib_load_.get())) lib_ready_ = true;
        else {
            UtilityFunctions::printerr("kit_app: ERROR the kit library did not load (see the log)");
            status("the kit library did not load (see the log)");
            failed_ = true;
        }
    }
    for (KitJobs::Result &r : jobs_.take()) {
        if (mcp_wait_job_ && r.job == mcp_wait_job_) {   // kit_build's answer
            json answer;
            if (!r.error.empty()) answer = {{"ok", false}, {"errors", json::array({{{"path", ""}, {"message", r.error}}})}};
            else if (r.outputs.empty()) answer = {{"ok", false}, {"errors", json::array({{{"path", ""}, {"message", "it has no outputs (a template)"}}})}};
            else {
                json built = json::object();
                for (const auto &[v, path] : r.outputs) built[v] = path;
                answer = {{"ok", true}, {"errors", json::array()}, {"id", r.kit}, {"built", built}};
            }
            const json id = mcp_wait_id_;
            mcp_wait_id_ = json(), mcp_wait_job_ = 0;
            mcp_.reply_tool(id, answer);
        }
        if (r.gen != gen_) continue;
        const std::string key = r.kit + "|" + r.style;
        pending_.erase(key);   // built_ has it now: a duplicate still running just lands again
        Built b;
        b.error = gstr(r.error);
        if (!r.outputs.empty()) {   // the output shown: `base`, else `straight`, else the first
            auto pick = r.outputs.front();
            for (const char *pref : {"straight", "base"})
                for (const auto &o : r.outputs) if (o.first == pref) pick = o;
            b.variant = gstr(pick.first), b.path = gstr(pick.second);
            warm_.push_back(b.path);
        }
        built_[key] = b;
    }
    if (!lib_ready_) return;
    const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
    while (!warm_.empty() && Time::get_singleton()->get_ticks_usec() - t0 < 4000) {
        const String path = warm_.front();
        warm_.pop_front();
        if (Node3D *n = lib_->instantiate(path)) memdelete(n);   // the library keeps its converted copy
        warmed_.insert(path);
    }
    if (!view_pending_ || !warm_.empty()) return;
    for (const auto &[key, prio] : pending_) if (prio <= 0) return;
    show_current(view_reframe_);
}

namespace {
int count_triangles(Node *n) {
    int t = 0;
    if (auto *mi = Object::cast_to<MeshInstance3D>(n)) {
        Ref<Mesh> m = mi->get_mesh();
        for (int s = 0; m.is_valid() && s < m->get_surface_count(); ++s) {
            const Array a = m->surface_get_arrays(s);
            const PackedInt32Array idx = a[Mesh::ARRAY_INDEX];
            const PackedVector3Array v = a[Mesh::ARRAY_VERTEX];
            t += (idx.is_empty() ? v.size() : idx.size()) / 3;
        }
    }
    for (int i = 0; i < n->get_child_count(); ++i) t += count_triangles(n->get_child(i));
    return t;
}
} // namespace

void KitApp::show_kit(String id, bool reframe) {
    if (id != kit_) bounds_ = json::object();
    const bool same = id == kit_ && plan_.is_empty() && shown_ == id;
    kit_ = id;
    plan_ = String();
    for (const auto &[kit, style] : jobs_.cancel(0))   // what the view waited for before: superseded
        if (auto it = pending_.find(kit + "|" + style); it != pending_.end() && it->second == 0) pending_.erase(it);
    String why, variant;
    bool pending = false;
    Node3D *n = kit_model(id, why, &variant, &pending);
    open_tab(id);
    auto part_bounds = [&](const String &shown) {   // the part boxes for picking and the selection, for that output
        KitDoc *d = doc();
        if (!d) return;
        const bool has_variant = d->doc.contains("outputs") && d->doc["outputs"].contains(cstr(shown)) && shown != "base";
        bounds_ = edit_->part_bounds(d->doc, has_variant ? cstr(shown) : std::string());
    };
    if (pending) {   // the old model stays while the same kit rebuilds (an edit); another kit shows "building"
        if (!same) clear_content(), triangles_ = 0;
        view_pending_ = true;
        view_reframe_ = view_reframe_ || reframe || !same;
        part_bounds(variant_of_.count(id) ? variant_of_[id] : String());
        status("building " + id + String::utf8("…"));
        draw_selection();
        refresh_ui();
        return;
    }
    view_pending_ = false;
    reframe = reframe || view_reframe_;
    view_reframe_ = false;
    clear_content();
    triangles_ = 0;
    if (!n) {
        UtilityFunctions::printerr("kit_app: ERROR kit ", id, ": ", why);
        status("kit " + id + " failed: " + why);
        failed_ = true;
        draw_selection();
        refresh_ui();
        return;
    }
    content_->add_child(n);
    shown_ = id;
    variant_of_[id] = variant;
    triangles_ = count_triangles(n);
    part_bounds(variant);
    if (reframe) {
        AABB box;
        bool any = false;
        grow(n, box, any);
        frame(any ? box : AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 1, 1)));
    }
    UtilityFunctions::print("kit_app: kit ready ", id, " ", (int64_t)Time::get_singleton()->get_ticks_msec(), " ms");
    status("kit " + id + (style_.is_empty() ? String() : " style " + style_));
    draw_selection();
    refresh_ui();
}

void KitApp::show_current(bool reframe) {
    if (!plan_.is_empty()) show_plan(plan_);
    else if (!kit_.is_empty()) show_kit(kit_, reframe);
    else refresh_ui();
}

void KitApp::show_plan(String id) {
    clear_content();
    for (const auto &[kit, style] : jobs_.cancel(0))
        if (auto it = pending_.find(kit + "|" + style); it != pending_.end() && it->second == 0) pending_.erase(it);
    view_pending_ = false;   // set again below while a placed kit is still building
    view_reframe_ = false;
    plan_ = id;
    kit_ = String();
    bounds_ = json::object();
    draw_selection();
    open_tab(id);
    const std::string want = cstr(id);
    const kitbash::TownPlan *town = nullptr;
    const kitbash::RoomPlan *room = nullptr;
    for (const auto &t : plans_.towns) if (t.id == want) town = &t;
    for (const auto &r : plans_.rooms) if (r.id == want) room = &r;
    for (const auto &l : plans_.layouts)
        if (l.id == want) {
            show_layout(l);
            return;
        }
    if (!town && !room) {
        UtilityFunctions::printerr("kit_app: ERROR no plan ", id);
        status("no plan " + id);
        failed_ = true;
        refresh_ui();
        return;
    }
    const double w = town ? town->w : room->w, d = town ? town->d : room->d;
    Ref<ImmediateMesh> lines;
    lines.instantiate();
    auto *lines_mi = memnew(MeshInstance3D);
    lines_mi->set_mesh(lines);
    lines_mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    content_->add_child(lines_mi);
    int failed = 0;
    auto place = [&](const kitbash::PlacedKit &p) {
        String why;
        bool pending = false;
        Node3D *n = kit_model(gstr(p.kit), why, nullptr, &pending);
        if (pending) { view_pending_ = true; return; }
        if (!n) {
            UtilityFunctions::printerr("kit_app: ERROR plan ", id, " kit ", gstr(p.kit), ": ", why);
            ++failed;
            failed_ = true;
            return;
        }
        n->set_position(Vector3(p.x, 0, p.z));
        n->set_rotation_degrees(Vector3(0, p.rotation, 0));
        content_->add_child(n);
    };
    auto label = [&](const String &text, Vector3 at, Color c) {
        auto *l = memnew(Label3D);
        l->set_text(text);
        l->set_position(at);
        l->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
        l->set_modulate(c);
        l->set_outline_size(8);
        l->set_font_size(48);
        l->set_pixel_size(0.003 * std::max(1.5, std::max(w, d) / 6.0));   // readable at the framing distance
        l->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
        content_->add_child(l);
    };
    // streets: flat ribbons (a triangle surface, before the line surface)
    if (town && !town->streets.empty()) {
        lines->surface_begin(Mesh::PRIMITIVE_TRIANGLES, flat_material(false));
        const Color road(0.55, 0.42, 0.28, 0.85);
        for (const auto &s : town->streets)
            for (size_t i = 0; i + 1 < s.points.size(); ++i) {
                const Vector3 a(s.points[i][0], 0.01, s.points[i][1]), b(s.points[i + 1][0], 0.01, s.points[i + 1][1]);
                const Vector3 side = (b - a).cross(Vector3(0, 1, 0)).normalized() * (s.width * 0.5);
                for (const Vector3 &v : {a - side, b - side, b + side, a - side, b + side, a + side}) {
                    lines->surface_set_color(road);
                    lines->surface_add_vertex(v);
                }
            }
        lines->surface_end();
    }
    lines->surface_begin(Mesh::PRIMITIVE_LINES, flat_material(true));
    const Color edge(1, 1, 1, 0.9);
    const double y = 0.03;
    line(lines.ptr(), edge, Vector3(0, y, 0), Vector3(w, y, 0));
    line(lines.ptr(), edge, Vector3(w, y, 0), Vector3(w, y, d));
    line(lines.ptr(), edge, Vector3(w, y, d), Vector3(0, y, d));
    line(lines.ptr(), edge, Vector3(0, y, d), Vector3(0, y, 0));
    if (town) {
        for (const auto &p : town->walls) place(p);
        for (const auto &p : town->plots) {
            const Color c = size_color(p.size);
            const Vector3 a(p.x, y + 0.01, p.z), b(p.x + p.w, y + 0.01, p.z), cc(p.x + p.w, y + 0.01, p.z + p.d),
                dd(p.x, y + 0.01, p.z + p.d);
            line(lines.ptr(), c, a, b);
            line(lines.ptr(), c, b, cc);
            line(lines.ptr(), c, cc, dd);
            line(lines.ptr(), c, dd, a);
            const Vector3 mid(p.x + p.w * 0.5, y + 0.01, p.z + p.d * 0.5), f = facing_dir(p.facing);
            const double half = (p.facing == 0 || p.facing == 180) ? p.d * 0.5 : p.w * 0.5;
            line(lines.ptr(), c, mid + f * half, mid + f * (half + 1.0));   // the front, one metre out
            String text = gstr(p.id) + "\n" + gstr(p.size) + vformat(" %sx%s m", p.w, p.d);
            if (!p.baseline.empty()) text += "\n" + gstr(p.baseline);
            label(text, mid + Vector3(0, 0.6, 0), c);
        }
    } else {
        for (const auto &p : room->pieces) place(p);
        Ref<SphereMesh> ball;
        ball.instantiate();
        ball->set_radius(0.12);
        ball->set_height(0.24);
        for (const auto &a : room->anchors) {
            const Color c = kind_color(a.kind);
            Ref<StandardMaterial3D> m;
            m.instantiate();
            m->set_albedo(c);
            m->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
            auto *mk = memnew(MeshInstance3D);
            mk->set_mesh(ball);
            mk->set_material_override(m);
            mk->set_position(Vector3(a.x, 0.12, a.z));
            content_->add_child(mk);
            const Vector3 at(a.x, 0.12, a.z);
            line(lines.ptr(), c, at, at + facing_dir(a.facing) * 0.45);
            label(gstr(a.id) + " (" + gstr(a.kind) + ")", at + Vector3(0, 0.35, 0), c);
        }
    }
    lines->surface_end();
    frame(AABB(Vector3(0, 0, 0), Vector3(w, std::max(w, d) * 0.1, d)), 1.15);
    status(vformat("plan %s (%sx%s m)%s%s", id, w, d, failed ? vformat(", %d kits failed", failed) : String(),
                   view_pending_ ? String::utf8(", building its kits…") : String()));
    refresh_ui();
}

// A town layout grown on the site with the seed: water, the square, streets, bridges, the walls as their kits, plots
// as filled rotated outlines (tinted by size, harbour plots violet) with a tick out of the front; baselines labelled.
// Only what has opened by --level is shown.
void KitApp::show_layout(const kitbash::TownLayout &lay) {
    const String id = gstr(lay.id);
    kitbash::Site site;
    if (!site_.empty()) {
        const json j = json::parse(site_, nullptr, false);
        auto r = j.is_discarded() ? kitbash::Result<kitbash::Site>::fail("site: not JSON") : kitbash::parse_site(j);
        if (!r) {
            UtilityFunctions::printerr("kit_app: ERROR ", gstr(r.error()));
            status(gstr(r.error()));
            failed_ = true;
            refresh_ui();
            return;
        }
        site = r.value();
    }
    const kitbash::GrownTown t = kitbash::grow_town(lay, site, seed_);
    Ref<ImmediateMesh> m;
    m.instantiate();
    auto *mi = memnew(MeshInstance3D);
    mi->set_mesh(m);
    mi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    content_->add_child(mi);
    auto tri = [&](Color c, Vector3 a, Vector3 b, Vector3 cc) {
        for (const Vector3 &v : {a, b, cc}) { m->surface_set_color(c); m->surface_add_vertex(v); }
    };
    auto quad = [&](Color c, Vector3 a, Vector3 b, Vector3 cc, Vector3 d) { tri(c, a, b, cc); tri(c, a, cc, d); };
    auto ribbon = [&](const std::vector<kitbash::Point> &pts, double width, double y, Color c) {
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const Vector3 a(pts[i][0], y, pts[i][1]), b(pts[i + 1][0], y, pts[i + 1][1]);
            const Vector3 dir = (b - a).normalized() * (width * 0.5);   // overlap the joints
            const Vector3 side = Vector3(-dir.z, 0, dir.x);
            quad(c, a - dir - side, b + dir - side, b + dir + side, a - dir + side);
        }
    };
    m->surface_begin(Mesh::PRIMITIVE_TRIANGLES, flat_material(false));
    const Color water(0.25, 0.45, 0.75);
    if (!site.river.empty()) ribbon(site.river, site.river_width, 0.004, water);
    if (!site.coast.empty()) {
        const double b = site.coast_water * Math_PI / 180.0;
        const Vector3 sea(std::sin(b) * 400, 0, -std::cos(b) * 400);
        for (size_t i = 0; i + 1 < site.coast.size(); ++i) {
            const Vector3 a(site.coast[i][0], 0.004, site.coast[i][1]), c(site.coast[i + 1][0], 0.004, site.coast[i + 1][1]);
            quad(water, a, c, c + sea, a + sea);
        }
    }
    const Vector3 sq(t.square_x, 0.006, t.square_z);
    for (int i = 0; i < 48; ++i) {
        const double a0 = Math_TAU * i / 48, a1 = Math_TAU * (i + 1) / 48;
        tri(Color(0.72, 0.64, 0.5), sq, sq + Vector3(std::cos(a0), 0, std::sin(a0)) * t.square_r,
            sq + Vector3(std::cos(a1), 0, std::sin(a1)) * t.square_r);
    }
    for (const auto &s : t.streets)
        if (s.opens_at <= level_) ribbon(s.points, s.width, 0.01, Color(0.55, 0.42, 0.28));
    for (const auto &b : t.bridges)
        if (b.opens_at <= level_) ribbon({b.a, b.b}, b.width, 0.02, Color(0.62, 0.62, 0.6));
    for (const auto &p : t.plots) {
        if (p.opens_at > level_) continue;
        const auto c = p.corners();
        const Color col = p.baseline == "harbour" ? Color(0.75, 0.35, 0.8) : size_color(p.size);
        quad(col.darkened(0.55), Vector3(c[0][0], 0.015, c[0][1]), Vector3(c[1][0], 0.015, c[1][1]),
             Vector3(c[2][0], 0.015, c[2][1]), Vector3(c[3][0], 0.015, c[3][1]));
    }
    m->surface_end();
    m->surface_begin(Mesh::PRIMITIVE_LINES, flat_material(true));
    const double y = 0.03;
    const Color edge(1, 1, 1, 0.9);
    line(m.ptr(), edge, Vector3(0, y, 0), Vector3(t.w, y, 0));
    line(m.ptr(), edge, Vector3(t.w, y, 0), Vector3(t.w, y, t.d));
    line(m.ptr(), edge, Vector3(t.w, y, t.d), Vector3(0, y, t.d));
    line(m.ptr(), edge, Vector3(0, y, t.d), Vector3(0, y, 0));
    for (const auto &p : t.plots) {
        if (p.opens_at > level_) continue;
        const auto c = p.corners();
        const Color col = p.baseline == "harbour" ? Color(0.75, 0.35, 0.8) : size_color(p.size);
        for (int i = 0; i < 4; ++i)
            line(m.ptr(), col, Vector3(c[i][0], y, c[i][1]), Vector3(c[(i + 1) % 4][0], y, c[(i + 1) % 4][1]));
        const Vector3 front((c[0][0] + c[1][0]) * 0.5, y, (c[0][1] + c[1][1]) * 0.5);
        const double r = p.facing * Math_PI / 180.0;
        line(m.ptr(), col, front, front + Vector3(std::sin(r), 0, -std::cos(r)) * 1.5);
        if (!p.baseline.empty() && p.baseline != "harbour") {
            auto *l = memnew(Label3D);
            l->set_text(gstr(p.id));
            l->set_position(Vector3(p.x, 2, p.z));
            l->set_billboard_mode(BaseMaterial3D::BILLBOARD_ENABLED);
            l->set_outline_size(10);
            l->set_font_size(64);
            l->set_pixel_size(0.003 * std::max(t.w, t.d) / 12.0);
            l->set_draw_flag(Label3D::FLAG_DISABLE_DEPTH_TEST, true);
            l->set_render_priority(100);   // after the (transparent) plot mesh, wherever the camera is
            content_->add_child(l);
        }
    }
    m->surface_end();
    int failed = 0;
    for (const auto &w : t.walls) {
        if (w.opens_at > level_) continue;
        String why;
        bool pending = false;
        Node3D *n = kit_model(gstr(w.kit), why, nullptr, &pending);
        if (pending) { view_pending_ = true; continue; }
        if (!n) {
            if (!failed) UtilityFunctions::printerr("kit_app: ERROR layout ", id, " kit ", gstr(w.kit), ": ", why);
            ++failed;
            failed_ = true;
            continue;
        }
        n->set_position(Vector3(w.x, 0, w.z));
        n->set_rotation_degrees(Vector3(0, w.rotation, 0));
        content_->add_child(n);
    }
    for (const std::string &b : t.missing) UtilityFunctions::print("kit_app: layout ", id, ": no room for baseline ", gstr(b));
    frame(AABB(Vector3(0, 0, 0), Vector3(t.w, std::max(t.w, t.d) * 0.1, t.d)), 1.0);
    int plots = 0;
    for (const auto &p : t.plots) plots += p.opens_at <= level_;
    status(vformat("layout %s seed %d level %d: %d plots, %d streets, %d bridges%s%s", id, (int64_t)seed_, level_, plots,
                   (int64_t)t.streets.size(), (int64_t)t.bridges.size(),
                   failed ? vformat(", %d wall kits failed", failed) : String(),
                   view_pending_ ? String::utf8(", building its kits…") : String()));
    refresh_ui();
}

void KitApp::frame(const AABB &box, double fit) {
    target_ = box.get_center();
    // a plan: the longest side x fit (tuned for a 50 degree view: kept as it was under the 40 degree one)
    if (!has_dist_ && fit > 0) dist_ = std::max(2.0, box.get_longest_axis_size() * fit * std::tan(25 * Math_PI / 180) / std::tan(20 * Math_PI / 180));
    else if (!has_dist_) dist_ = std::max(box.size.length() * 0.5, 0.25) / std::sin(20 * Math_PI / 180) * 1.15;
    // the floor: KitStage's 32 m under a kit, stretched to cover a plan
    const double s = fit > 0 ? std::max(1.0, box.get_longest_axis_size() / 32.0 * 1.6) : 1.0;
    floor_->set_scale(Vector3(s, 1, s));
    floor_->set_position(fit > 0 ? Vector3(box.get_center().x, 0, box.get_center().z) : Vector3());
    place_camera();
}

void KitApp::place_camera() {
    pitch_ = std::clamp(pitch_, -89.0, 10.0);
    dist_ = std::clamp(dist_, 0.5, 400.0);
    const double y = yaw_ * Math_PI / 180.0, p = pitch_ * Math_PI / 180.0;
    const Vector3 off(std::cos(p) * std::sin(y), -std::sin(p), std::cos(p) * std::cos(y));
    camera_->set_position(target_ + off * dist_);
    camera_->look_at(target_, Vector3(0, 1, 0));
    camera_->set_far(std::max(500.0, dist_ * 4));
    // KitViewport's 40 degree camera over the viewport hole: with the panels, the window's view is widened so the
    // hole spans 40 degrees, and shifted so the target sits in the middle of the hole
    const Vector2 vs = get_viewport()->get_visible_rect().size;
    const bool panels = ui_ && ui_->is_visible();
    const double hole_h = std::max(1.0, (double)vs.y - (panels ? TOP_H + BOTTOM_H : 0.0f));
    camera_->set_fov(2 * std::atan(std::tan(20 * Math_PI / 180) * vs.y / hole_h) * 180 / Math_PI);
    const double half_h = dist_ * std::tan(camera_->get_fov() * Math_PI / 360.0);
    const double half_w = half_h * vs.x / std::max(1.0f, vs.y);
    camera_->set_h_offset(panels ? -(LEFT_W - RIGHT_W) / std::max(1.0f, vs.x) * half_w : 0.0);
    camera_->set_v_offset(panels ? (TOP_H - BOTTOM_H) / std::max(1.0f, vs.y) * half_h : 0.0);
}

void KitApp::set_night(double n) {
    night_ = std::clamp(n, 0.0, 1.0);
    kitbash_godot::KitLibrary::set_night(night_);
    sun_->set_param(Light3D::PARAM_ENERGY, 1.4 * (1.0 - 0.9 * night_));
    sun_->set_color(Color(1.0, 0.88, 0.72).lerp(Color(0.55, 0.65, 1.0), night_));
    env_->set_bg_energy_multiplier(1.0 - 0.85 * night_);
    env_->set_ambient_light_energy(0.45 * (1.0 - 0.8 * night_));
}

void KitApp::on_night(double value) { set_night(value); }

void KitApp::_unhandled_input(const Ref<InputEvent> &event) {
    if (key(event)) return;
    if (auto *mb = Object::cast_to<InputEventMouseButton>(event.ptr())) {
        const Vector2 at = mb->get_position(), vs = get_viewport()->get_visible_rect().size;
        const bool inside = !ui_ || !ui_->is_visible() ||
            (at.x > LEFT_W && at.x < vs.x - RIGHT_W && at.y > TOP_H && at.y < vs.y - BOTTOM_H);
        if (!inside && mb->is_pressed()) return;
        const MouseButton b = mb->get_button_index();
        if (b == MOUSE_BUTTON_LEFT || b == MOUSE_BUTTON_RIGHT) {
            if (mb->is_pressed()) {
                press_at_ = at, drag_px_ = 0;
                // Duskwind's KitViewport: a press on a part drags it with Move / Rotate, or with any tool when it is
                // already the selection; anywhere else the drag orbits
                KitDoc *d = plan_.is_empty() && armed_id_.is_empty() && b == MOUSE_BUTTON_LEFT ? doc() : nullptr;
                Vector3 hit;
                const std::string part = d ? hit_part(at, &hit) : std::string();
                part_drag_ = !part.empty() && (tool_ != "select" || part == d->selected);
                if (part_drag_) {
                    drag_part_ = part, drag_anchor_ = hit, drag_base_ = d->doc, drag_key_.clear(), drag_sent_ = false;
                    if (part != d->selected) select(part);
                }
            } else if (dragging_ && drag_px_ < 4) {   // a click, not a drag
                if (b == MOUSE_BUTTON_RIGHT && !armed_id_.is_empty()) armed_id_ = String(), status("disarmed"), refresh_ui();
                else if (b == MOUSE_BUTTON_LEFT && !armed_id_.is_empty()) place_armed(at);
                else if (b == MOUSE_BUTTON_LEFT && !part_drag_) pick(at);
            }
            dragging_ = mb->is_pressed();
            if (!dragging_) part_drag_ = false;
        } else if (mb->is_pressed() && b == MOUSE_BUTTON_WHEEL_UP) { dist_ *= 0.9; place_camera(); }
        else if (mb->is_pressed() && b == MOUSE_BUTTON_WHEEL_DOWN) { dist_ /= 0.9; place_camera(); }
    } else if (auto *mm = Object::cast_to<InputEventMouseMotion>(event.ptr())) {
        if (!dragging_) return;
        drag_px_ += mm->get_relative().length();
        if (drag_px_ < 4) return;
        if (part_drag_) { drag_to(mm->get_position()); return; }
        yaw_ -= mm->get_relative().x * 0.4;
        pitch_ -= mm->get_relative().y * 0.4;
        place_camera();
    }
}

void KitApp::_process(double delta) {
    static bool drawn = false;   // the first frame is on screen
    if (!drawn && Engine::get_singleton()->get_frames_drawn() > 0)
        drawn = true, UtilityFunctions::print("kit_app: first frame ", (int64_t)Time::get_singleton()->get_ticks_msec(), " ms");
    if (ui_) {
        const Vector2 s = get_viewport()->get_visible_rect().size;
        if (s != last_size_) {
            last_size_ = s;
            ui_->set_position(Vector2(0, 0));
            ui_->set_size(s);
            place_camera();
        }
    }
    if (turntable_ && !dragging_) {
        yaw_ += 14.0 * delta;   // Duskwind's turntable speed
        place_camera();
    }
    if (mcp_on_ && mcp_.poll()) {   // stdin ended: the client is gone
        mcp_on_ = false;
        get_tree()->quit(0);
        return;
    }
    pump_builds();
    if (mcp_on_) pump_mcp();
    if (failed_ && shot_frames_ > 0 && shot_id_.is_null()) {   // a kit of the shot failed to build
        UtilityFunctions::printerr("kit_app: ERROR no shot: ", status_);
        get_tree()->quit(1);
        return;
    }
    if (check_frames_ > 0 && !view_pending_ && --check_frames_ == 0) {
        const bool ok = check_drag();
        UtilityFunctions::print(ok ? "kit_app: drag check OK" : "kit_app: ERROR drag check failed");
        get_tree()->quit(ok ? 0 : 1);
        return;
    }
    if (thumb_vp_) pump_thumbs();
    const bool thumbs_busy = thumb_vp_ && (!thumb_cur_.is_empty() || thumb_need_ > 0 || !thumb_seen_);
    if (shot_frames_ > 0 && !view_pending_ && !(thumbs_busy && shot_id_.is_null()) && --shot_frames_ == 0) take_shot();
}

void KitApp::take_shot() {
    if (!shot_id_.is_null()) {   // an MCP kb_shot: answer, put the panels back, keep running
        Ref<Image> img = get_viewport()->get_texture()->get_image();
        json answer;
        if (img.is_null() || img->is_empty()) answer = {{"ok", false}, {"errors", json::array({{{"path", ""}, {"message", "the viewport gave no image"}}})}};
        else {
            img->convert(Image::FORMAT_RGBA8);
            DirAccess::make_dir_recursive_absolute(shot_out_.get_base_dir());
            if (img->save_png(shot_out_) != OK)
                answer = {{"ok", false}, {"errors", json::array({{{"path", "out"}, {"message", "cannot write " + cstr(shot_out_)}}})}};
            else answer = {{"ok", true}, {"errors", json::array()}, {"path", cstr(shot_out_)},
                           {"width", img->get_width()}, {"height", img->get_height()}};
        }
        if (shot_hid_ui_ && ui_) ui_->set_visible(true), place_camera();
        UtilityFunctions::print("kit_app: mcp shot ", shot_out_);
        const json id = shot_id_;
        shot_id_ = json();
        mcp_.reply_tool(id, answer);
        return;
    }
    Ref<Image> img = get_viewport()->get_texture()->get_image();
    if (img.is_null() || img->is_empty()) {
        UtilityFunctions::printerr("kit_app: ERROR the viewport gave no image (run windowed, not --headless)");
        get_tree()->quit(1);
        return;
    }
    img->convert(Image::FORMAT_RGBA8);
    String out = shot_.is_empty() ? sheet_ : shot_;
    if (!sheet_.is_empty()) {
        Ref<Image> art = Image::load_from_file(concept_);
        if (art.is_null() || art->is_empty()) {
            UtilityFunctions::printerr("kit_app: ERROR cannot read the concept image ", concept_);
            get_tree()->quit(1);
            return;
        }
        art->convert(Image::FORMAT_RGBA8);
        const int h = img->get_height(), side = std::min(img->get_width(), h);
        art->resize(std::max(1, art->get_width() * h / art->get_height()), h, Image::INTERPOLATE_LANCZOS);
        Ref<Image> sheet = Image::create_empty(art->get_width() + side, h, false, Image::FORMAT_RGBA8);
        sheet->blit_rect(art, Rect2i(0, 0, art->get_width(), h), Vector2i(0, 0));
        sheet->blit_rect(img, Rect2i((img->get_width() - side) / 2, 0, side, h), Vector2i(art->get_width(), 0));
        img = sheet;
    }
    DirAccess::make_dir_recursive_absolute(out.get_base_dir());
    if (img->save_png(out) != OK) {
        UtilityFunctions::printerr("kit_app: ERROR cannot write ", out);
        get_tree()->quit(1);
        return;
    }
    UtilityFunctions::print("kit_app: shot ", out, " ", img->get_width(), "x", img->get_height());
    get_tree()->quit(0);
}

} // namespace kitbash_app
