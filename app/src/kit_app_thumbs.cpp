// kit_app_thumbs.cpp -- the asset dock's kit thumbnails, as senchara's KitThumbnails renders them: an offscreen
// SubViewport (192 px, its own world, a transparent background, KitStage's lights) and a fixed three-quarter camera
// (yaw 35, elevation 35) pulled in until the model's box just fits. Only the tiles on screen are built (priority 1 on
// the workers, kit_jobs.hpp), and one built kit is rendered per two frames; each PNG is cached under <cache>/thumbs/
// and re-rendered only when its kit file is newer. The dock shows a tile's PNG once it exists.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/viewport_texture.hpp>
#include <godot_cpp/classes/world_environment.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <algorithm>
#include <cmath>

namespace kitbash_app {

namespace {
std::string cstr(const String &s) { return s.utf8().get_data(); }
constexpr int SIZE = 192;   // senchara's tile render size
constexpr int REFRESH_EVERY = 8;   // thumbnails between panel rebuilds while the queue drains
constexpr int TICK = 6;            // frames between looks at which tiles are on screen

void grow_box(Node *n, AABB &box, bool &any) {
    if (auto *mi = Object::cast_to<MeshInstance3D>(n)) {
        const AABB b = mi->get_global_transform().xform(mi->get_aabb());
        box = any ? box.merge(b) : b;
        any = true;
    }
    for (int i = 0; i < n->get_child_count(); ++i) grow_box(n->get_child(i), box, any);
}

// KitStage::frame's direction, then KitThumbnails::frame_tight: the distance at which every corner of the box fits
// 92% of the square frame.
void frame_tight(Camera3D *cam, const AABB &box) {
    const double y = 35 * Math_PI / 180, e = 35 * Math_PI / 180;
    const Vector3 target = box.get_center();
    const Vector3 dir(std::sin(y) * std::cos(e), std::sin(e), std::cos(y) * std::cos(e));
    cam->set_position(target + dir * 10);
    cam->look_at(target, Vector3(0, 1, 0));
    const Basis b = cam->get_transform().basis;
    const Vector3 bx = b.get_column(0), by = b.get_column(1), bz = b.get_column(2);
    const double t = std::tan(cam->get_fov() * Math_PI / 360.0) * 0.92;
    double dist = 0.05;
    for (int i = 0; i < 8; ++i) {
        const Vector3 o = box.get_endpoint(i) - target;
        dist = std::max(dist, std::max(std::abs(o.dot(bx)), std::abs(o.dot(by))) / t + o.dot(bz));
    }
    cam->set_position(target + bz * dist);
    const double r = box.size.length() * 0.5;
    cam->set_near(std::max(0.01, dist - r * 2.0));
    cam->set_far(dist + r * 4.0 + 50.0);
}
} // namespace

String KitApp::thumb_file(const String &kit) const {
    return cache_dir_.path_join("thumbs").path_join(kit.replace(":", "__") + ".png");
}

void KitApp::make_thumbs() {
    thumb_vp_ = memnew(SubViewport);
    thumb_vp_->set_size(Vector2i(SIZE, SIZE));
    thumb_vp_->set_use_own_world_3d(true);
    thumb_vp_->set_transparent_background(true);
    thumb_vp_->set_update_mode(SubViewport::UPDATE_DISABLED);
    add_child(thumb_vp_);
    Ref<Environment> env = stage_environment();
    env->set_background(Environment::BG_CLEAR_COLOR);
    auto *we = memnew(WorldEnvironment);
    we->set_environment(env);
    thumb_vp_->add_child(we);
    stage_lights(thumb_vp_);
    thumb_cam_ = memnew(Camera3D);
    thumb_cam_->set_fov(35);
    thumb_vp_->add_child(thumb_cam_);
    thumb_cam_->make_current();
    DirAccess::make_dir_recursive_absolute(cache_dir_.path_join("thumbs"));
    want_thumbs();
}

// Which kits have a fresh PNG (a stat each; nothing is built here).
void KitApp::want_thumbs() {
    if (!thumb_vp_) return;
    thumb_failed_.clear();
    for (const String &k : kits_) {
        const auto e = catalog_.kits.find(cstr(k));
        const String png = thumb_file(k);
        const uint64_t made = FileAccess::file_exists(png) ? FileAccess::get_modified_time(png) : 0;
        const uint64_t src = e == catalog_.kits.end() ? 0 : FileAccess::get_modified_time(String::utf8(e->second.file.c_str()));
        if (made && made >= src) thumb_ready_.insert(k);
        else thumb_ready_.erase(k);
    }
    thumb_tick_ = 0;
}

// The kit tiles whose rect meets the dock's area, top to bottom (a tile scrolled out of the dock lies outside it).
std::vector<String> KitApp::visible_tiles() const {
    std::vector<std::pair<Vector2, String>> on;
    if (!ui_ || !ui_->is_visible() || dock_tab_ != "kits") return {};
    const Vector2 vs = get_viewport()->get_visible_rect().size;
    const Rect2 dock(LEFT_W, vs.y - BOTTOM_H, vs.x - LEFT_W - RIGHT_W, BOTTOM_H);
    for (const auto &r : ui_->press_rects())
        if (r.dom_key.rfind("tile:kit|", 0) == 0 && r.rect.intersects(dock))
            on.emplace_back(r.rect.position, String::utf8(r.dom_key.c_str() + 9));
    std::sort(on.begin(), on.end(), [](const auto &a, const auto &b) {
        return a.first.y != b.first.y ? a.first.y < b.first.y : a.first.x < b.first.x;
    });
    std::vector<String> out;
    for (const auto &[at, id] : on) out.push_back(id);
    return out;
}

void KitApp::pump_thumbs() {
    if (!thumb_cur_.is_empty()) {
        if (--thumb_wait_ > 0) return;   // the frame it was queued in has not been drawn yet
        Ref<Image> img = thumb_vp_->get_texture()->get_image();
        if (img.is_valid() && !img->is_empty()) {
            img->convert(Image::FORMAT_RGBA8);
            if (img->save_png(thumb_file(thumb_cur_)) == OK) thumb_ready_.insert(thumb_cur_);
        }
        thumb_model_->queue_free();
        thumb_model_ = nullptr;
        thumb_cur_ = String();
        --thumb_need_;
        if (++thumb_since_refresh_ >= REFRESH_EVERY || thumb_need_ <= 0) thumb_since_refresh_ = 0, refresh_ui();
        return;
    }
    if (thumb_tick_++ % TICK) return;
    // the tiles on screen still without a PNG: their builds replace the queued ones (the dock may have scrolled)
    for (const auto &[kit, style] : jobs_.cancel(1))
        if (auto it = pending_.find(kit + "|" + style); it != pending_.end() && it->second == 1) pending_.erase(it);
    const std::vector<String> on = visible_tiles();
    thumb_seen_ = thumb_seen_ || !on.empty() || dock_tab_ != "kits" || kits_.is_empty() || !ui_->is_visible();
    thumb_need_ = 0;
    String ready;
    for (const String &id : on) {
        if (thumb_ready_.count(id) || thumb_failed_.count(id)) continue;
        String why;
        bool pending = false;
        const String path = resolve(id, why, nullptr, pending, 1);
        if (path.is_empty() && !pending) { thumb_failed_.insert(id); continue; }   // the tile keeps its placeholder
        ++thumb_need_;
        if (ready.is_empty() && !path.is_empty()) ready = id;
    }
    if (ready.is_empty()) return;
    String why;
    Node3D *n = kit_model(ready, why, nullptr, nullptr, 1);
    if (!n) { thumb_failed_.insert(ready), --thumb_need_; return; }
    thumb_vp_->add_child(n);
    AABB box;
    bool any = false;
    grow_box(n, box, any);
    if (!any) { n->queue_free(), thumb_failed_.insert(ready), --thumb_need_; return; }
    frame_tight(thumb_cam_, box);
    thumb_model_ = n;
    thumb_cur_ = ready;
    thumb_wait_ = 2;
    thumb_tick_ = 0;   // look again right after this one is saved
    thumb_vp_->set_update_mode(SubViewport::UPDATE_ONCE);
}

} // namespace kitbash_app
