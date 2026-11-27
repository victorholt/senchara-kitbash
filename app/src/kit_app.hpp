// kit_app.hpp -- the standalone kit app's one node (docs/app.md): a LoomUI side panel (data dirs, kits, styles, plans,
// the night), a 3D preview with an orbit camera over a 1 m grid under a sun and sky, and scripted shots
// (--shot / --sheet) for checks and render sheets. kit_app.cpp: scene, preview, shots; kit_app_ui.cpp: the panel.
#pragma once
#include "kit_builder.hpp"
#include "kit_library.hpp"

#include "core/plans.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <map>
#include <string>
#include <vector>

class LoomWidgetSurface;

namespace kitbash_app {
using namespace godot;

class KitApp : public Node3D {
    GDCLASS(KitApp, Node3D)
public:
    static constexpr float PANEL_W = 340;

    void _ready() override;
    void _process(double delta) override;
    void _unhandled_input(const Ref<InputEvent> &event) override;
    void _exit_tree() override;

    void on_command(const Dictionary &cmd);   // the panel's events (LoomWidgetSurface "command")
    void on_night(double value);              // the day/night slider

protected:
    static void _bind_methods();

private:
    // kit_app.cpp
    void parse_args();
    void make_scene();
    bool reload();                     // re-read the data dirs: builder, library, plans; forget built kits
    void show_kit(const String &id);
    void show_plan(const String &id);
    Node3D *kit_model(const String &id, String &why);   // build (cached per kit + style) and instantiate
    void frame(const AABB &box, double fit = 1.7);   // aim at the box; distance = longest side x fit
    void place_camera();
    void set_night(double n);
    void take_shot();
    void status(const String &s);
    // kit_app_ui.cpp
    void make_ui();
    void refresh_ui();

    // arguments
    std::vector<std::string> dirs_;
    String cache_dir_, shot_, sheet_, concept_, arg_kit_, arg_plan_;
    bool panel_ = false, has_yaw_ = false, has_pitch_ = false, has_dist_ = false;

    // runtime
    Ref<kitbash_godot::KitLibrary> lib_;
    Ref<kitbash_godot::KitBuilder> builder_;
    kitbash::Plans plans_;
    std::map<std::string, String> built_;   // "<kit>|<style>" -> GLB path
    std::map<String, String> instance_of_;   // template -> its first instance (a template builds nothing)
    PackedStringArray kits_, styles_;

    // scene
    Node3D *content_ = nullptr;
    Camera3D *camera_ = nullptr;
    DirectionalLight3D *sun_ = nullptr;
    Ref<Environment> env_;
    Vector3 target_;
    double yaw_ = 45, pitch_ = -30, dist_ = 6, night_ = 0;
    bool dragging_ = false;
    int shot_frames_ = -1;
    bool failed_ = false;   // the data, the kit or a plan kit did not load: a shot quits 1 without a PNG

    // panel
    LoomWidgetSurface *ui_ = nullptr;
    HSlider *night_slider_ = nullptr;
    String filter_, style_, kit_, plan_, status_;
    Vector2 last_size_;
};

} // namespace kitbash_app
