// kit_app.hpp -- the standalone kit app's one node (docs/app.md): the Duskwind editor's KITBASH workspace in LoomUI -- a
// header (brand, document tabs, search, Hot-reload), the icon rail, the toolbar (Select / Move / Rotate, grid, Mirror,
// Duplicate, Delete, Turntable, Undo / Redo / Save), the 3D viewport with its chips, the asset dock (thumbnail grid)
// under it, the KITS tree and the INSPECTOR on the right, a status bar -- over a 3D preview with an orbit camera, part
// picking, drag move / rotate and a selection box; kit editing through the library's KitEdit ops (kit_edit_host.hpp)
// with undo / redo and a canonical save; scripted shots (--shot / --sheet); an MCP server over stdio (--mcp).
// kit_app.cpp: scene, preview, camera, shots; kit_app_edit.cpp: documents, ops, picking, drags, keys;
// kit_app_ui.cpp: the panels; kit_app_thumbs.cpp: the dock's thumbnails; kit_app_mcp.cpp: the MCP tools;
// kit_jobs.cpp: the build workers (docs/app.md "Threading": the main thread never builds a kit).
#pragma once
#include "kit_edit_host.hpp"
#include "kit_jobs.hpp"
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
#include <godot_cpp/classes/sub_viewport.hpp>
#include <godot_cpp/variant/dictionary.hpp>

#include <deque>
#include <future>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

class LoomWidgetSurface;

namespace kitbash_app {
using namespace godot;

// senchara KitStage's environment and lights, shared by the viewport and the thumbnail renderer (kit_app.cpp)
Ref<Environment> stage_environment();
DirectionalLight3D *stage_lights(Node *parent);   // adds the key (shadows) and fill lights; returns the key

class KitApp : public Node3D {
    GDCLASS(KitApp, Node3D)
public:
    // what the panels cover round the viewport, in px (app/ui/app.css holds the same numbers): the rail on the left;
    // the splitter + side column on the right; header + toolbar on top; splitter + dock + status bar below
    static constexpr float LEFT_W = 54, RIGHT_W = 516, TOP_H = 88, BOTTOM_H = 352;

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
    bool open_builder();               // the workers' dirs: the data dirs + every unsaved document (an overlay)
    void show_kit(String id, bool reframe = true);   // by value: called with kit_ itself (a String self-assignment empties it)
    void show_plan(String id);         // a town or room plan, or a town layout (grown with seed_, site_, level_)
    void show_layout(const kitbash::TownLayout &layout);
    void show_current(bool reframe);   // the kit or plan on screen again (after a rebuild or an edit)
    // A kit's model for the current dirs, or null: `pending` = its build (queued at `prio` if not yet) or the library
    // is not in yet; else `why` says why it has none. resolve() is the same without instantiating: its GLB path.
    Node3D *kit_model(const String &id, String &why, String *variant = nullptr, bool *pending = nullptr, int prio = 0);
    String resolve(const String &id, String &why, String *variant, bool &pending, int prio);
    void request(const std::string &kit, const std::string &style, int prio);
    void pump_builds();                // each frame: the library's load, the workers' inbox, GLB loads under a budget
    void clear_content();
    // aim at the box: KitCamera::frame's distance (its bounding sphere fits the 40 degree view), or with `fit` the
    // longest side x fit (plans)
    void frame(const AABB &box, double fit = 0);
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
    std::string hit_part(const Vector2 &at, Vector3 *point = nullptr);   // the part under the cursor (its box)
    void drag_to(const Vector2 &at);   // a Move / Rotate drag: one undo step, snapped to the grid / 15 degrees
    json add_part(const String &kind, const std::string &id, const json &at = json());   // the dock's placement
    void place_armed(const Vector2 &at);
    bool check_drag();                 // --check-drag: a Move and a Rotate drag through the real mouse path   // the armed dock tile, where the click meets the ground (grid-snapped)

    // kit_app_ui.cpp
    void make_ui();
    void refresh_ui();
    void on_field(const String &field, const String &value);   // an inspector field committed
    void open_tab(const String &id);   // a document tab for the kit or plan shown (header)

    // kit_app_thumbs.cpp
    void make_thumbs();                // the offscreen SubViewport (a fixed three-quarter camera)
    void want_thumbs();                // queue every kit whose cached PNG is missing or older than its file
    void pump_thumbs();                // each frame: queue the visible tiles' builds; render one built kit, save the PNG
    std::vector<String> visible_tiles() const;   // the dock's kit tiles on screen, top to bottom
    String thumb_file(const String &kit) const;   // <cache>/thumbs/<kit>.png

    // kit_app_mcp.cpp
    void start_mcp();
    json mcp_call(const std::string &name, const json &args, const json &id);
    void pump_mcp();                   // answer a call that waited for the view (or a kit_build) once it is ready
    json state_of(bool with_doc);      // kb_state's answer

    // arguments
    std::vector<std::string> dirs_;
    String cache_dir_, shot_, sheet_, concept_, arg_kit_, arg_plan_;
    std::string site_;                 // --site: a site's JSON (inline, or read from the file named)
    uint64_t seed_ = 1;                // --seed
    int level_ = 3;                    // --level: a layout shows what has opened by this town level
    bool panel_ = false, has_yaw_ = false, has_pitch_ = false, has_dist_ = false, mcp_on_ = false;

    // runtime
    Ref<kitbash_godot::KitLibrary> lib_;
    kitbash::Catalog catalog_;
    std::unique_ptr<KitEditHost> edit_;
    std::map<String, KitDoc> docs_;    // every kit opened this session (edits survive switching kits)
    kitbash::Plans plans_;
    // builds (kit_jobs.hpp): what the main thread knows of the workers' results for the current dirs (`gen_`)
    KitJobs jobs_;
    uint64_t gen_ = 0;
    struct Built { String path, variant, error; };   // path "" + no error = a template (builds nothing)
    std::map<std::string, Built> built_;   // "<kit>|<style>"
    std::map<std::string, int> pending_;   // the same key -> the priority it is queued at
    std::deque<String> warm_;              // built GLBs not yet loaded into the library (a few per frame)
    std::set<String> warmed_;
    std::map<String, String> variant_of_;  // kit -> the output last shown (part bounds while it rebuilds)
    std::future<std::shared_ptr<kitbash_godot::KitLibrary::Prepared>> lib_load_;   // the library's images, decoding
    bool lib_ready_ = false;
    bool view_pending_ = false, view_reframe_ = false;   // the kit / plan on screen waits for builds
    String shown_;                         // the kit whose model is on screen ("" = none, or a plan)
    std::map<String, String> instance_of_;   // template -> its first instance (a template builds nothing)
    PackedStringArray kits_, styles_;
    json bounds_ = json::object();     // the shown kit's part bounds (kit space)
    json palette_ = json::object();    // KitEditHost::describe(): what Add part offers
    int triangles_ = 0;

    // scene
    Node3D *content_ = nullptr;
    Node3D *floor_ = nullptr;          // KitStage's 32 m floor and grid; stretched under a plan
    MeshInstance3D *selection_mi_ = nullptr;
    Ref<ImmediateMesh> selection_mesh_;
    Camera3D *camera_ = nullptr;
    DirectionalLight3D *sun_ = nullptr;
    Ref<Environment> env_;
    Vector3 target_;
    double yaw_ = 35, pitch_ = -35, dist_ = 6, night_ = 0;   // KitCamera's 3/4 view
    bool dragging_ = false, turntable_ = false;
    Vector2 press_at_;
    double drag_px_ = 0;
    int shot_frames_ = -1, check_frames_ = -1;
    bool failed_ = false;   // the data, the kit or a plan kit did not load: a shot quits 1 without a PNG
    double grid_ = 0.1;     // the nudge step in metres

    // an MCP call waiting for the view (kb_open, kb_edit...) or for its build (kit_build)
    json mcp_wait_id_, mcp_wait_answer_;
    std::string mcp_wait_tool_;
    uint64_t mcp_wait_job_ = 0, mcp_wait_until_ = 0;   // kit_build's job; the deadline (ticks ms)

    // an MCP shot waiting for frames
    json shot_id_;
    String shot_out_;
    bool shot_hid_ui_ = false;

    // panels
    LoomWidgetSurface *ui_ = nullptr;
    HSlider *night_slider_ = nullptr;
    String filter_, style_, kit_, plan_, status_;
    Vector2 last_size_;
    String tool_ = "select";           // the toolbar's Select / Move / Rotate
    std::vector<String> tabs_;         // the document tabs: kits and plans opened this session, in order
    int tab_first_ = 0;                // the first tab shown (the arrows slide the strip)
    String search_, dock_tab_ = "kits", dock_filter_;
    std::set<String> collapsed_;       // KITS tree folders / kits and inspector groups the user closed
    std::set<String> expanded_;        // kits opened in the tree beyond the shown one; plan folders
    String armed_kind_, armed_id_;     // a dock tile armed for placement (piece / primitive / generator)

    // a Move / Rotate drag on a part
    bool part_drag_ = false, drag_sent_ = false;
    std::string drag_part_, drag_key_;
    Vector3 drag_anchor_;
    json drag_base_;

    // thumbnails (kit_app_thumbs.cpp)
    SubViewport *thumb_vp_ = nullptr;
    Camera3D *thumb_cam_ = nullptr;
    Node3D *thumb_model_ = nullptr;
    String thumb_cur_;
    int thumb_wait_ = 0, thumb_since_refresh_ = 0, thumb_tick_ = 0, thumb_need_ = 0;
    bool thumb_seen_ = false;          // the dock's tiles have been laid out (a panel shot waits for them)
    std::set<String> thumb_ready_;     // kits with a fresh PNG on disk
    std::set<String> thumb_failed_;    // kits that build nothing to show (until the next re-read)

    KitMcp mcp_;
};

} // namespace kitbash_app
