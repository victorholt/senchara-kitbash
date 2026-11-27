// kit_app.cpp -- the scene, the preview (a kit or a plan), the orbit camera, the night and the scripted shots.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
#include <godot_cpp/classes/label3d.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/plane_mesh.hpp>
#include <godot_cpp/classes/procedural_sky_material.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/classes/scene_tree.hpp>
#include <godot_cpp/classes/sky.hpp>
#include <godot_cpp/classes/sphere_mesh.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/classes/viewport.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>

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
        else if (key == "--plan") arg_plan_ = val;
        else if (key == "--style") style_ = val;
        else if (key == "--cache") cache_dir_ = val;
        else if (key == "--panel") panel_ = true;   // keep the side panel in a shot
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
    if (cache_dir_.is_empty()) cache_dir_ = ProjectSettings::get_singleton()->globalize_path("user://kit_cache");
}

void KitApp::_ready() {
    parse_args();
    make_scene();
    if (!reload()) failed_ = true, UtilityFunctions::printerr("kit_app: ERROR loading the data dirs: ", status_);
    set_night(night_);
    if (panel_ || (shot_.is_empty() && sheet_.is_empty())) make_ui();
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

void KitApp::make_scene() {
    env_.instantiate();
    Ref<ProceduralSkyMaterial> sky_mat;
    sky_mat.instantiate();
    Ref<Sky> sky;
    sky.instantiate();
    sky->set_material(sky_mat);
    env_->set_background(Environment::BG_SKY);
    env_->set_sky(sky);
    env_->set_ambient_source(Environment::AMBIENT_SOURCE_SKY);
    env_->set_tonemapper(Environment::TONE_MAPPER_FILMIC);
    auto *we = memnew(WorldEnvironment);
    we->set_environment(env_);
    add_child(we);

    sun_ = memnew(DirectionalLight3D);
    sun_->set_rotation_degrees(Vector3(-50, 35, 0));
    sun_->set_shadow(true);
    add_child(sun_);

    camera_ = memnew(Camera3D);
    camera_->set_fov(50);
    add_child(camera_);
    camera_->make_current();

    // the ground, and a grid of 1 m cells (every 10th line brighter)
    Ref<PlaneMesh> plane;
    plane.instantiate();
    plane->set_size(Vector2(4000, 4000));
    Ref<StandardMaterial3D> ground;
    ground.instantiate();
    ground->set_albedo(Color(0.36, 0.38, 0.33));
    ground->set_roughness(1);
    plane->set_material(ground);
    auto *g = memnew(MeshInstance3D);
    g->set_mesh(plane);
    g->set_position(Vector3(0, -0.005, 0));
    add_child(g);
    Ref<ImmediateMesh> grid;
    grid.instantiate();
    grid->surface_begin(Mesh::PRIMITIVE_LINES, flat_material(true));
    const int n = 80;
    for (int i = -n; i <= n; ++i) {
        const Color c = i % 10 == 0 ? Color(1, 1, 1, 0.5) : Color(1, 1, 1, 0.12);
        line(grid.ptr(), c, Vector3(i, 0.002, -n), Vector3(i, 0.002, n));
        line(grid.ptr(), c, Vector3(-n, 0.002, i), Vector3(n, 0.002, i));
    }
    grid->surface_end();
    auto *gi = memnew(MeshInstance3D);
    gi->set_mesh(grid);
    gi->set_cast_shadows_setting(GeometryInstance3D::SHADOW_CASTING_SETTING_OFF);
    add_child(gi);

    content_ = memnew(Node3D);
    add_child(content_);
}

bool KitApp::reload() {
    lib_.instantiate();
    builder_.instantiate();
    built_.clear();
    PackedStringArray dirs;
    for (const std::string &d : dirs_) dirs.append(gstr(d));
    kits_ = PackedStringArray();
    styles_ = PackedStringArray();
    plans_ = kitbash::Plans();
    if (!builder_->open(dirs)) { status(builder_->last_error()); return false; }
    if (!lib_->load(dirs)) { status("the kit library did not load (see the log)"); return false; }
    kits_ = builder_->kit_ids();
    styles_ = builder_->style_ids();
    auto cat = kitbash::Catalog::load(dirs_);
    if (!cat) { status(gstr(cat.error())); return false; }
    plans_ = kitbash::load_plans(cat.value());
    instance_of_.clear();
    for (const auto &[id, e] : cat->kits)   // id order: the first instance wins
        if (e.def.contains("template") && e.def["template"].is_string()) {
            const String t = gstr(e.def["template"].get<std::string>());
            if (!instance_of_.count(t)) instance_of_[t] = gstr(id);
        }
    for (const std::string &e : plans_.errors) UtilityFunctions::print("kit_app: plan refused: ", gstr(e));
    status(vformat("loaded %d kits, %d styles, %d town plans, %d room plans", kits_.size(), styles_.size(),
                   (int64_t)plans_.towns.size(), (int64_t)plans_.rooms.size()));
    return true;
}

void KitApp::status(const String &s) {
    status_ = s;
    UtilityFunctions::print("kit_app: ", s);
}

Node3D *KitApp::kit_model(const String &id, String &why) {
    String style;
    if (builder_->needs_style(id)) style = !style_.is_empty() ? style_ : (styles_.is_empty() ? String() : styles_[0]);
    const std::string key = cstr(id) + "|" + cstr(style);
    auto it = built_.find(key);
    if (it == built_.end()) {
        const Dictionary out = builder_->build(id, style, cache_dir_);
        if (out.is_empty() && builder_->last_error().is_empty() && instance_of_.count(id))
            return kit_model(instance_of_[id], why);   // a template: show its first instance
        if (out.is_empty()) {
            why = builder_->last_error().is_empty() ? String("it has no outputs") : builder_->last_error();
            return nullptr;
        }
        const Array keys = out.keys();
        String pick = keys[0];
        for (const char *pref : {"straight", "base"})
            if (out.has(pref)) pick = pref;
        it = built_.emplace(key, String(out[pick])).first;
    }
    Node3D *n = lib_->instantiate(it->second);
    if (!n) why = "cannot load " + it->second;
    return n;
}

void KitApp::show_kit(const String &id) {
    for (int i = content_->get_child_count() - 1; i >= 0; --i) content_->get_child(i)->queue_free();
    kit_ = id;
    plan_ = String();
    String why;
    Node3D *n = kit_model(id, why);
    if (!n) {
        UtilityFunctions::printerr("kit_app: ERROR kit ", id, ": ", why);
        status("kit " + id + " failed: " + why);
        failed_ = true;
        refresh_ui();
        return;
    }
    content_->add_child(n);
    AABB box;
    bool any = false;
    grow(n, box, any);
    frame(any ? box : AABB(Vector3(-0.5, 0, -0.5), Vector3(1, 1, 1)));
    status("kit " + id + (style_.is_empty() ? String() : " style " + style_));
    refresh_ui();
}

void KitApp::show_plan(const String &id) {
    for (int i = content_->get_child_count() - 1; i >= 0; --i) content_->get_child(i)->queue_free();
    plan_ = id;
    kit_ = String();
    const std::string want = cstr(id);
    const kitbash::TownPlan *town = nullptr;
    const kitbash::RoomPlan *room = nullptr;
    for (const auto &t : plans_.towns) if (t.id == want) town = &t;
    for (const auto &r : plans_.rooms) if (r.id == want) room = &r;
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
        Node3D *n = kit_model(gstr(p.kit), why);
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
    status(vformat("plan %s (%sx%s m)%s", id, w, d, failed ? vformat(", %d kits failed", failed) : String()));
    refresh_ui();
}

void KitApp::frame(const AABB &box, double fit) {
    target_ = box.get_center();
    if (!has_dist_) dist_ = std::max(2.0, (double)box.get_longest_axis_size() * fit);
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
    // with the panel, shift the view so the target sits in the middle of what the panel leaves visible
    const Vector2 vs = get_viewport()->get_visible_rect().size;
    const double half_w = dist_ * std::tan(camera_->get_fov() * Math_PI / 360.0) * vs.x / std::max(1.0f, vs.y);
    camera_->set_h_offset(ui_ ? -PANEL_W / std::max(1.0f, vs.x) * half_w : 0.0);
}

void KitApp::set_night(double n) {
    night_ = std::clamp(n, 0.0, 1.0);
    kitbash_godot::KitLibrary::set_night(night_);
    sun_->set_param(Light3D::PARAM_ENERGY, 1.0 - 0.9 * night_);
    sun_->set_color(Color(1, 0.95, 0.85).lerp(Color(0.55, 0.65, 1.0), night_));
    env_->set_bg_energy_multiplier(1.0 - 0.85 * night_);
    env_->set_ambient_light_energy(1.0 - 0.8 * night_);
}

void KitApp::on_night(double value) { set_night(value); }

void KitApp::_unhandled_input(const Ref<InputEvent> &event) {
    if (auto *mb = Object::cast_to<InputEventMouseButton>(event.ptr())) {
        if (ui_ && mb->get_position().x < PANEL_W) return;
        if (mb->get_button_index() == MOUSE_BUTTON_LEFT || mb->get_button_index() == MOUSE_BUTTON_RIGHT)
            dragging_ = mb->is_pressed();
        else if (mb->is_pressed() && mb->get_button_index() == MOUSE_BUTTON_WHEEL_UP) { dist_ *= 0.9; place_camera(); }
        else if (mb->is_pressed() && mb->get_button_index() == MOUSE_BUTTON_WHEEL_DOWN) { dist_ /= 0.9; place_camera(); }
    } else if (auto *mm = Object::cast_to<InputEventMouseMotion>(event.ptr())) {
        if (!dragging_) return;
        yaw_ -= mm->get_relative().x * 0.4;
        pitch_ -= mm->get_relative().y * 0.4;
        place_camera();
    }
}

void KitApp::_process(double) {
    if (ui_) {
        const Vector2 s = get_viewport()->get_visible_rect().size;
        if (s != last_size_) {
            last_size_ = s;
            ui_->set_position(Vector2(0, 0));
            ui_->set_size(Vector2(PANEL_W, s.y));
            place_camera();
        }
    }
    if (shot_frames_ > 0 && --shot_frames_ == 0) take_shot();
}

void KitApp::take_shot() {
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
