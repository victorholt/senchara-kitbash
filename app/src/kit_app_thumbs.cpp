// kit_app_thumbs.cpp -- the asset dock's kit thumbnails, as senchara's KitThumbnails renders them: an offscreen
// SubViewport (192 px, its own world, a transparent background, KitStage's lights) and a fixed three-quarter camera
// (yaw 35, elevation 35) pulled in until the model's box just fits. One kit per two frames; each PNG is cached under
// <cache>/thumbs/ and re-rendered only when its kit file is newer. The dock shows a tile's PNG once it exists.
#include "kit_app.hpp"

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

void KitApp::want_thumbs() {
    if (!thumb_vp_) return;
    thumb_queue_.clear();
    for (const String &k : kits_) {
        const auto e = catalog_.kits.find(cstr(k));
        const String png = thumb_file(k);
        const uint64_t made = FileAccess::file_exists(png) ? FileAccess::get_modified_time(png) : 0;
        const uint64_t src = e == catalog_.kits.end() ? 0 : FileAccess::get_modified_time(String::utf8(e->second.file.c_str()));
        if (made && made >= src) thumb_ready_.insert(k);
        else thumb_ready_.erase(k), thumb_queue_.push_back(k);
    }
    std::reverse(thumb_queue_.begin(), thumb_queue_.end());   // popped from the back: id order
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
        if (++thumb_since_refresh_ >= REFRESH_EVERY || thumb_queue_.empty()) thumb_since_refresh_ = 0, refresh_ui();
        return;
    }
    while (!thumb_queue_.empty()) {
        const String id = thumb_queue_.back();
        thumb_queue_.pop_back();
        String why;
        Node3D *n = kit_model(id, why);
        if (!n) continue;   // never a blank: the tile keeps its placeholder (the kit's error shows when it is opened)
        thumb_vp_->add_child(n);
        AABB box;
        bool any = false;
        grow_box(n, box, any);
        if (!any) { n->queue_free(); continue; }
        frame_tight(thumb_cam_, box);
        thumb_model_ = n;
        thumb_cur_ = id;
        thumb_wait_ = 2;
        thumb_vp_->set_update_mode(SubViewport::UPDATE_ONCE);
        return;
    }
}

} // namespace kitbash_app
