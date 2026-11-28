// kit_app_mcp.cpp -- the MCP tools (docs/app.md "MCP"). Two families:
//   kit_validate / kit_describe / kit_edit / kit_build -- senchara's editor MCP commands of the same names (files in,
//     positioned errors out; a file is written only when ok);
//   kb_* -- the live app, named after the Duskwind kitbash editor's events (kb_select, kb_view, kb_frame, kb_save,
//     kb_undo, kb_redo): list, open, select, edit, undo / redo, rebuild, view, frame, shot, save, state.
// Every answer is {ok, errors: [{path, message}], ...}.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include "core/styles.hpp"

#include <godot_cpp/classes/os.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }
json refused(const std::string &path, const std::string &message) {
    return {{"ok", false}, {"errors", json::array({{{"path", path}, {"message", message}}})}};
}
json ok(json extra = json::object()) {
    extra["ok"] = true;
    extra["errors"] = json::array();
    return extra;
}
constexpr uint64_t WAIT_MS = 120000;   // how long a call waits for its build
json str(const char *d) { return {{"type", "string"}, {"description", d}}; }
json num(const char *d) { return {{"type", "number"}, {"description", d}}; }

// Relative paths are taken against the directory the app was started from (senchara's rule).
std::string abs_path(const std::string &p) {
    if (p.empty()) return p;
    std::filesystem::path f = std::filesystem::u8path(p);
    if (f.is_relative()) {
        const String pwd = OS::get_singleton()->get_environment("PWD");
        f = (pwd.is_empty() ? std::filesystem::current_path() : std::filesystem::u8path(cstr(pwd))) / f;
    }
    const auto u8 = f.lexically_normal().u8string();
    return std::string(u8.begin(), u8.end());
}
bool read_json(const std::string &file, json &out, json &err) {
    std::ifstream in(file, std::ios::binary);
    if (!in) { err = refused("file", "cannot read " + file); return false; }
    std::stringstream ss;
    ss << in.rdbuf();
    out = json::parse(ss.str(), nullptr, false);
    if (out.is_discarded() || !out.is_object()) { err = refused("file", file + ": not a JSON object"); return false; }
    return true;
}
const json OPS_DOC = {{"type", "array"},
    {"description", "KitEdit ops by name, applied in order as ONE step: {\"op\": \"move\", \"id\": \"seat\", \"delta\": [0, 0.1, 0]}. "
                    "add_part {spec}, move {id, delta, old_at?}, set_transform {id, at?, rot?}, rotate {id, axis, degrees}, "
                    "mirror {id, axis}, duplicate {id}, remove {id}, set_material {id, material}, set_param {id, key, value}, "
                    "set_instance_param {key, value}, snap_to_socket {id, socket, target_id, target_socket}"}};
} // namespace

void KitApp::start_mcp() {
    using T = KitMcp::Tool;
    std::vector<T> tools = {
        {"kit_validate", "Check a kit file as the builder does: every problem positioned.", {{"file", str("the kit JSON file")}}, {"file"}},
        {"kit_describe", "The palette: primitives and generators with their params schemas, pieces, materials, edit_ops; with a file, also that kit.",
         {{"file", str("a kit JSON file (optional)")}}, {}},
        {"kit_edit", "Apply KitEdit ops to a kit file; written (canonical JSON) to `out`, else back to the file, only when ok.",
         {{"file", str("the kit JSON file")}, {"ops", OPS_DOC}, {"out", str("write here instead of the file")}}, {"file", "ops"}},
        {"kit_build", "Build a kit file of a loaded data dir into the app's cache: `built` = {variant: GLB path}.",
         {{"file", str("the kit JSON file (inside a --data dir)")}, {"style", str("the style pack (default: the shown one)")}}, {"file"}},
        {"kb_list", "Every loaded kit, style pack, town plan and room plan.", json::object(), {}},
        {"kb_open", "Show a kit (and open it for editing) or a plan; optionally switch the style pack first. Answers once it is built (wait=false: at once, `pending` true while it builds).",
         {{"kit", str("a kit id")}, {"plan", str("a town or room plan id, or a town layout id (grown with the app's --seed / --site / --level)")}, {"style", str("a style pack id; \"\" = default")},
          {"wait", {{"type", "boolean"}, {"description", "answer after the build (default true)"}}}}, {}},
        {"kb_select", "Select a part of the open kit (\"\" = the kit).", {{"part", str("a part id")}}, {"part"}},
        {"kb_edit", "Apply KitEdit ops to the open kit as one undo step; the viewport shows the unsaved result.", {{"ops", OPS_DOC}}, {"ops"}},
        {"kb_undo", "Undo the last edit of the open kit.", json::object(), {}},
        {"kb_redo", "Redo.", json::object(), {}},
        {"kb_save", "Save the open kit's JSON (canonical form) to its file; refused while it does not validate.", json::object(), {}},
        {"kb_rebuild", "Re-read every data dir (unsaved documents are kept) and show the kit or plan again.", json::object(), {}},
        {"kb_view", "Set the camera: yaw / pitch in degrees (yaw 0 = in front on +Z, pitch above the horizon), distance in m, or a preset.",
         {{"yaw", num("degrees")}, {"pitch", num("degrees above the horizon")}, {"distance", num("metres")},
          {"preset", {{"type", "string"}, {"enum", {"front", "side", "top"}}}}}, {}},
        {"kb_frame", "Frame the selected part, else the whole kit or plan.", json::object(), {}},
        {"kb_shot", "Render the window to a PNG (panels hidden unless panel=true); answers its path and size.",
         {{"out", str("the PNG path")}, {"panel", {{"type", "boolean"}, {"description", "keep the panels"}}}}, {"out"}},
        {"kb_state", "What is shown: kit or plan, style, selection, file, dirty, parts, triangles; doc=true adds the document.",
         {{"doc", {{"type", "boolean"}, {"description", "include the kit document"}}}}, {}},
    };
    // A call that changes what the view shows answers once the workers have built it (or after WAIT_MS: refused).
    mcp_.start(std::move(tools), [this](const std::string &n, const json &a, const json &id) {
        static const std::set<std::string> waits = {"kb_open", "kb_edit", "kb_undo", "kb_redo", "kb_save", "kb_rebuild", "kb_frame"};
        json r = mcp_call(n, a, id);
        if (r.is_null() || !r.value("ok", false) || !view_pending_ || !waits.count(n) || (n == "kb_open" && !a.value("wait", true)))
            return r;
        mcp_wait_id_ = id.is_null() ? json(0) : id;
        mcp_wait_tool_ = n;
        mcp_wait_answer_ = r;
        mcp_wait_until_ = Time::get_singleton()->get_ticks_msec() + WAIT_MS;
        return json();   // answered from pump_mcp
    });
    UtilityFunctions::print("kit_app: MCP on stdin / stdout");
}

// `shown`: the kit whose model is on screen ("" while it builds, or for a plan); `pending`: the view waits for builds.
json KitApp::state_of(bool with_doc) {
    KitDoc *d = plan_.is_empty() ? doc() : nullptr;
    json s = ok({{"kit", cstr(kit_)}, {"plan", cstr(plan_)}, {"style", cstr(style_)}, {"status", cstr(status_)},
                 {"triangles", triangles_}, {"failed", failed_}, {"shown", cstr(shown_)}, {"pending", view_pending_}});
    if (d) {
        s["file"] = d->file;
        s["selected"] = d->selected;
        s["dirty"] = d->dirty();
        s["parts"] = json::array();
        for (const json &p : d->doc.value("parts", json::array())) s["parts"].push_back(p.value("id", ""));
        if (with_doc) s["doc"] = d->doc;
    }
    return s;
}

void KitApp::pump_mcp() {
    if (mcp_wait_id_.is_null()) return;
    const bool late = Time::get_singleton()->get_ticks_msec() > mcp_wait_until_;
    if (!late && (mcp_wait_job_ || view_pending_)) return;   // kit_build's answer comes from pump_builds
    json answer = mcp_wait_answer_;
    if (late) answer = refused("", "timed out waiting for the build (" + std::to_string(WAIT_MS / 1000) + " s)");
    else if (mcp_wait_tool_ == "kb_open" || mcp_wait_tool_ == "kb_rebuild")
        answer = failed_ ? refused(plan_.is_empty() ? "kit" : "plan", cstr(status_)) : state_of(false);
    const json id = mcp_wait_id_;
    mcp_wait_id_ = json(), mcp_wait_job_ = 0;
    mcp_.reply_tool(id, answer);
}

json KitApp::mcp_call(const std::string &name, const json &a, const json &id) {
    if (!edit_) return refused("", "the data did not load: " + cstr(status_));
    auto state = [&](bool with_doc) { return state_of(with_doc); };
    if (name == "kit_validate" || name == "kit_describe" || name == "kit_edit") {
        json kit, err;
        const std::string file = abs_path(a.value("file", ""));
        if (!file.empty() && !read_json(file, kit, err)) return err;
        if (name == "kit_describe") {
            json r = ok(palette_);
            if (!file.empty()) r["kit"] = kit;
            return r;
        }
        if (name == "kit_validate") {
            const json e = edit_->validate(kit);
            return {{"ok", e.empty()}, {"errors", e}};
        }
        json r = edit_->apply(kit, a["ops"]);
        if (!r.value("ok", false)) return r;
        const std::string out = a.contains("out") ? abs_path(a["out"].get<std::string>()) : file;
        std::ofstream f(out, std::ios::binary | std::ios::trunc);
        if (!(f << canonical(r["kit"])) || !f.flush()) return refused("out", "cannot write " + out);
        json res = ok({{"written", out}});
        if (r.contains("added")) res["added"] = r["added"];
        return res;
    }
    if (name == "kit_build") {
        const std::string file = abs_path(a.value("file", ""));
        std::string kid;
        for (const auto &[k, e] : catalog_.kits)
            if (std::filesystem::u8path(e.file).lexically_normal() == std::filesystem::u8path(file)) kid = k;
        if (kid.empty()) return refused("file", file + " is not a kit of a loaded data dir");
        String style = a.contains("style") ? gstr(a["style"].get<std::string>()) : style_;
        if (kitbash::needs_style(catalog_.kits[kid].def) && style.is_empty() && !styles_.is_empty()) style = styles_[0];
        // on a worker, ahead of the view (priority -1, never cancelled); answered from pump_builds
        mcp_wait_job_ = jobs_.submit(-1, kid, cstr(style));
        mcp_wait_id_ = id.is_null() ? json(0) : id;
        mcp_wait_tool_ = name;
        mcp_wait_until_ = Time::get_singleton()->get_ticks_msec() + WAIT_MS;
        return json();
    }
    if (name == "kb_list") {
        json r = ok({{"kits", json::array()}, {"styles", json::array()}, {"town_plans", json::array()}, {"room_plans", json::array()}});
        for (const String &k : kits_) r["kits"].push_back(cstr(k));
        for (const String &s : styles_) r["styles"].push_back(cstr(s));
        for (const auto &t : plans_.towns) r["town_plans"].push_back(t.id);
        r["town_layouts"] = json::array();
        for (const auto &l : plans_.layouts) r["town_layouts"].push_back(l.id);
        for (const auto &t : plans_.rooms) r["room_plans"].push_back(t.id);
        return r;
    }
    if (name == "kb_open") {
        if (a.contains("style")) {
            const String s = gstr(a["style"].get<std::string>());
            if (!s.is_empty() && !styles_.has(s)) return refused("style", "no style pack " + cstr(s));
            style_ = s;
        }
        failed_ = false;
        if (a.contains("plan")) {
            show_plan(gstr(a["plan"].get<std::string>()));
            if (failed_) return refused("plan", cstr(status_));
        } else if (a.contains("kit")) {
            const String k = gstr(a["kit"].get<std::string>());
            if (!kits_.has(k)) return refused("kit", "no kit " + cstr(k));
            show_kit(k);
            if (failed_) return refused("kit", cstr(status_));
        } else show_current(true);
        return state(false);
    }
    if (name == "kb_select") {
        KitDoc *d = plan_.is_empty() ? doc() : nullptr;
        if (!d) return refused("", "open a kit first");
        const std::string part = a["part"];
        bool found = part.empty();
        for (const json &p : d->doc.value("parts", json::array())) found = found || p.value("id", "") == part;
        if (!found) return refused("part", "no part " + part);
        select(part);
        return state(false);
    }
    if (name == "kb_edit") {
        json r = edit(a["ops"]);
        return r;
    }
    if (name == "kb_undo" || name == "kb_redo") return undo(name == "kb_redo");
    if (name == "kb_save") return save();
    if (name == "kb_rebuild") {
        if (!reload()) return refused("", cstr(status_));
        show_current(false);
        return state(false);
    }
    if (name == "kb_view") {
        if (a.contains("preset")) {
            const std::string p = a["preset"];
            if (p != "front" && p != "side" && p != "top") return refused("preset", "unknown preset " + p);
            view_preset(gstr(p));
        }
        if (a.contains("yaw")) yaw_ = a["yaw"].get<double>();
        if (a.contains("pitch")) pitch_ = -a["pitch"].get<double>();   // ours: negative = above
        if (a.contains("distance")) dist_ = a["distance"].get<double>();
        place_camera();
        return ok({{"yaw", yaw_}, {"pitch", -pitch_}, {"distance", dist_}});
    }
    if (name == "kb_frame") {
        KitDoc *d = plan_.is_empty() ? doc() : nullptr;
        if (d && bounds_.contains(d->selected)) {
            const json &b = bounds_[d->selected];
            const Vector3 lo(b["min"][0].get<double>(), b["min"][1].get<double>(), b["min"][2].get<double>());
            const Vector3 hi(b["max"][0].get<double>(), b["max"][1].get<double>(), b["max"][2].get<double>());
            frame(AABB(lo, hi - lo));
        } else show_current(true);
        return ok({{"distance", dist_}});
    }
    if (name == "kb_shot") {
        if (!shot_id_.is_null() || shot_frames_ > 0) return refused("", "a shot is already pending");
        shot_out_ = gstr(abs_path(a["out"].get<std::string>()));
        if (!shot_out_.ends_with(".png")) return refused("out", "expected a .png path");
        shot_hid_ui_ = ui_ && ui_->is_visible() && !a.value("panel", false);
        if (shot_hid_ui_) ui_->set_visible(false), place_camera();
        shot_id_ = id.is_null() ? json(0) : id;
        shot_frames_ = 4;   // the panels gone and the frame drawn before the capture
        return json();      // answered from take_shot
    }
    if (name == "kb_state") return state(a.value("doc", false));
    return refused("", "unknown tool " + name);
}

} // namespace kitbash_app
