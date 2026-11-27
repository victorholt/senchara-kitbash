// kit_app.hpp -- the standalone kit app's one node (docs/app.md): the Duskwind kitbash editor's layout in LoomUI -- a
// toolbar, the outline (documents, data, styles, kits with their parts, plans) on the left, the 3D viewport in the
// middle, the inspector (kit / part / template params) on the right, a status bar -- over a 3D preview with an orbit
// camera, part picking and a selection box; kit editing through the library's KitEdit ops (kit_edit_host.hpp) with
// undo / redo and a canonical save; scripted shots (--shot / --sheet); an MCP server over stdio (--mcp, kit_mcp.hpp).
// kit_app.cpp: scene, preview, camera, shots; kit_app_edit.cpp: documents, ops, picking, keys;
// kit_app_ui.cpp: the panels; kit_app_mcp.cpp: the MCP tools.
#pragma once
#include "kit_builder.hpp"
#include "kit_edit_host.hpp"
#include "kit_library.hpp"
#include "kit_mcp.hpp"

#include "core/town_layout.hpp"

#include <godot_cpp/classes/camera3d.hpp>
#include <godot_cpp/classes/directional_light3d.hpp>
#include <godot_cpp/classes/environment.hpp>
#include <godot_cpp/classes/h_slider.hpp>
#include <godot_cpp/classes/immediate_mesh.hpp>
#include <godot_cpp/classes/input_event.hpp>
#include <godot_cpp/classes/mesh_instance3d.hpp>
#include <godot_cpp/classes/node3d.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <map>
#include <memory>
#include <string>
#include <vector>

class LoomWidgetSurface;

namespace kitbash_app {
using namespace godot;

class KitApp : public Node3D {
    GDCLASS(KitApp, Node3D)
public:
    // the panel sizes in px (app/ui/app.css holds the same numbers)
    static constexpr float LEFT_W = 300, RIGHT_W = 330, TOP_H = 40, BOTTOM_H = 26;

    void _ready() override;
    void _process(double delta) override;
    void _unhandled_input(const Ref<InputEvent> &event) override;
    void _exit_tree() override;

    void on_command(const Dictionary &cmd);   // the panels' events (LoomWidgetSurface "command")
    void on_night(double value);              // the day/night slider

protected:
    static void _bind_methods();

private:
    // kit_app.cpp
    void parse_args();
    void make_scene();
    bool reload();                     // re-read the data dirs: catalog, builder, library, plans, the edit host
    bool open_builder();               // the builder over the data dirs + every unsaved document (an overlay)
    void show_kit(String id, bool reframe = true);   // by value: called with kit_ itself (a String self-assignment empties it)
    void show_plan(String id);         // a town or room plan, or a town layout (grown with seed_, site_, level_)
    void show_layout(const kitbash::TownLayout &layout);
    void show_current(bool reframe);   // the kit or plan on screen again (after a rebuild or an edit)
    Node3D *kit_model(const String &id, String &why, String *variant = nullptr);
    void frame(const AABB &box, double fit = 1.7);   // aim at the box; distance = longest side x fit
    void place_camera();
    void set_night(double n);
    void take_shot();
    void status(const String &s);

    // kit_app_edit.cpp
    KitDoc *doc();                     // the shown kit's document (opened on first use), or nullptr
    json edit(const json &ops);        // {ok, errors, added?}: through KitEdit, one undo step, preview rebuilt
    json undo(bool redo);
    json save();
    void select(const std::string &part);
    void after_edit();                 // overlay + builder + preview + bounds + panels
    void draw_selection();
    void pick(const Vector2 &at);      // a click in the viewport: the part whose box the ray enters first
    bool key(const Ref<InputEvent> &event);
    void view_preset(const String &name);
    json part_op(const char *op, const json &extra = json::object());   // an op on the selection

    // kit_app_ui.cpp
    void make_ui();
    void refresh_ui();
    void on_field(const String &field, const String &value);   // an inspector field committed

    // kit_app_mcp.cpp
    void start_mcp();
    json mcp_call(const std::string &name, const json &args, const json &id);

    // arguments
    std::vector<std::string> dirs_;
    String cache_dir_, shot_, sheet_, concept_, arg_kit_, arg_plan_;
    std::string site_;                 // --site: a site's JSON (inline, or read from the file named)
    uint64_t seed_ = 1;                // --seed
    int level_ = 3;                    // --level: a layout shows what has opened by this town level
    bool panel_ = false, has_yaw_ = false, has_pitch_ = false, has_dist_ = false, mcp_on_ = false;

    // runtime
    Ref<kitbash_godot::KitLibrary> lib_;
    Ref<kitbash_godot::KitBuilder> builder_;
    kitbash::Catalog catalog_;
    std::unique_ptr<KitEditHost> edit_;
    std::map<String, KitDoc> docs_;    // every kit opened this session (edits survive switching kits)
    kitbash::Plans plans_;
    std::map<std::string, String> built_;   // "<kit>|<style>" -> GLB path
    std::map<std::string, String> built_variant_;   // the same key -> the output shown
    std::map<String, String> instance_of_;   // template -> its first instance (a template builds nothing)
    PackedStringArray kits_, styles_;
    json bounds_ = json::object();     // the shown kit's part bounds (kit space)
    json palette_ = json::object();    // KitEditHost::describe(): what Add part offers
    int triangles_ = 0;

    // scene
    Node3D *content_ = nullptr;
    MeshInstance3D *selection_mi_ = nullptr;
    Ref<ImmediateMesh> selection_mesh_;
    Camera3D *camera_ = nullptr;
    DirectionalLight3D *sun_ = nullptr;
    Ref<Environment> env_;
    Vector3 target_;
    double yaw_ = 45, pitch_ = -30, dist_ = 6, night_ = 0;
    bool dragging_ = false, turntable_ = false;
    Vector2 press_at_;
    double drag_px_ = 0;
    int shot_frames_ = -1;
    bool failed_ = false;   // the data, the kit or a plan kit did not load: a shot quits 1 without a PNG
    double grid_ = 0.1;     // the nudge step in metres

    // an MCP shot waiting for frames
    json shot_id_;
    String shot_out_;
    bool shot_hid_ui_ = false;

    // panels
    LoomWidgetSurface *ui_ = nullptr;
    HSlider *night_slider_ = nullptr;
    String filter_, style_, kit_, plan_, status_;
    Vector2 last_size_;

    KitMcp mcp_;
};

} // namespace kitbash_app
