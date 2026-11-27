// kit_app_edit.cpp -- editing (docs/app.md "Editing"): the open documents, KitEdit ops as undo steps, the live preview
// of unsaved edits (an overlay data dir, kit_app.cpp open_builder), Save, picking, the selection box and the keys of
// the Duskwind kitbash editor (senchara docs/modding/kitbash-editor.md "Tools and keys").
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/standard_material3d.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include <cmath>
#include <limits>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }
json refused(const std::string &path, const std::string &message) {
    return {{"ok", false}, {"errors", json::array({{{"path", path}, {"message", message}}})}};
}
Vector3 v3(const json &a) { return Vector3(a[0].get<double>(), a[1].get<double>(), a[2].get<double>()); }
} // namespace

KitDoc *KitApp::doc() {
    if (kit_.is_empty()) return nullptr;
    auto it = docs_.find(kit_);
    if (it != docs_.end()) return &it->second;
    auto e = catalog_.kits.find(cstr(kit_));
    if (e == catalog_.kits.end()) return nullptr;
    auto d = KitDoc::load(e->first, e->second.file);
    if (!d) { status(gstr(d.error())); return nullptr; }
    return &docs_.emplace(kit_, std::move(d.value())).first->second;
}

json KitApp::edit(const json &ops) {
    KitDoc *d = doc();
    if (!d || !edit_) return refused("", "open a kit first");
    json r = edit_->apply(d->doc, ops);
    if (!r.value("ok", false)) {
        const json &e = r["errors"];
        if (!e.empty()) status("refused: " + gstr(e[0].value("path", "")) + ": " + gstr(e[0].value("message", "")));
        refresh_ui();
        return r;
    }
    d->commit(r["kit"]);
    if (r.contains("added") && r["added"].is_string()) d->selected = r["added"];
    else if (!d->selected.empty()) {   // a removed part leaves the selection on the kit
        bool still = false;
        for (const json &p : d->doc.value("parts", json::array())) still = still || p.value("id", "") == d->selected;
        if (!still) d->selected.clear();
    }
    after_edit();
    json out = {{"ok", true}, {"errors", json::array()}, {"dirty", d->dirty()}, {"selected", d->selected}};
    if (r.contains("added")) out["added"] = r["added"];
    return out;
}

json KitApp::undo(bool redo) {
    KitDoc *d = doc();
    if (!d) return refused("", "open a kit first");
    auto &from = redo ? d->redo : d->undo;
    auto &to = redo ? d->undo : d->redo;
    if (from.empty()) return refused("", redo ? "nothing to redo" : "nothing to undo");
    to.push_back(std::move(d->doc));
    d->doc = std::move(from.back());
    from.pop_back();
    after_edit();
    return {{"ok", true}, {"errors", json::array()}, {"dirty", d->dirty()}};
}

// Save: refused while the document does not validate (nothing written); else its canonical JSON over the file, then
// a re-read so the build, the library and every plan see it.
json KitApp::save() {
    KitDoc *d = doc();
    if (!d || !edit_) return refused("", "open a kit first");
    const json errors = edit_->validate(d->doc);
    if (!errors.empty()) {
        status("not saved: " + gstr(errors[0].value("path", "")) + ": " + gstr(errors[0].value("message", "")));
        refresh_ui();
        return {{"ok", false}, {"errors", errors}};
    }
    const bool was_hand = d->hand_formatted(), changed = d->dirty();
    const std::string file = d->file;
    if (auto w = d->save(); !w) return refused("file", w.error());
    UtilityFunctions::print("kit_app: saved ", gstr(file));
    reload();
    show_current(false);
    status("saved " + gstr(file) + (was_hand ? String(" (rewritten in canonical form)") : String()));
    refresh_ui();
    return {{"ok", true}, {"errors", json::array()}, {"file", file}, {"changed", changed}, {"reformatted", was_hand}};
}

void KitApp::select(const std::string &part) {
    if (KitDoc *d = doc()) d->selected = part;
    draw_selection();
    refresh_ui();
}

void KitApp::after_edit() {
    if (!open_builder()) {
        refresh_ui();
        return;
    }
    lib_->clear_cache();   // the same GLB path now holds the edit
    show_kit(kit_, false);
}

void KitApp::draw_selection() {
    selection_mesh_->clear_surfaces();
    KitDoc *d = plan_.is_empty() ? doc() : nullptr;
    if (!d || d->selected.empty() || !bounds_.contains(d->selected)) return;
    const json &b = bounds_[d->selected];
    const Vector3 lo = v3(b["min"]), hi = v3(b["max"]);
    Ref<StandardMaterial3D> m;
    m.instantiate();
    m->set_shading_mode(BaseMaterial3D::SHADING_MODE_UNSHADED);
    m->set_flag(BaseMaterial3D::FLAG_DISABLE_DEPTH_TEST, true);   // on top of the model, like Duskwind's KitOverlay
    m->set_albedo(Color(1.0, 0.72, 0.2));
    selection_mesh_->surface_begin(Mesh::PRIMITIVE_LINES, m);
    auto corner = [&](int i) { return Vector3(i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z); };
    for (int i = 0; i < 8; ++i)
        for (int bit : {1, 2, 4})
            if (!(i & bit)) {
                selection_mesh_->surface_add_vertex(corner(i));
                selection_mesh_->surface_add_vertex(corner(i | bit));
            }
    selection_mesh_->surface_end();
}

// The camera's ray through the click against every part's box; the box it enters first wins (KitPick's rule).
void KitApp::pick(const Vector2 &at) {
    if (!plan_.is_empty() || !doc()) return;
    const Vector3 o = camera_->project_ray_origin(at), dir = camera_->project_ray_normal(at);
    std::string best;
    double best_t = std::numeric_limits<double>::max();
    for (auto it = bounds_.begin(); it != bounds_.end(); ++it) {
        const Vector3 lo = v3((*it)["min"]), hi = v3((*it)["max"]);
        double t0 = 0, t1 = std::numeric_limits<double>::max();
        bool hit = true;
        for (int a = 0; a < 3 && hit; ++a) {
            if (std::abs(dir[a]) < 1e-9) { hit = o[a] >= lo[a] && o[a] <= hi[a]; continue; }
            double ta = (lo[a] - o[a]) / dir[a], tb = (hi[a] - o[a]) / dir[a];
            if (ta > tb) std::swap(ta, tb);
            t0 = std::max(t0, ta);
            t1 = std::min(t1, tb);
            hit = t0 <= t1;
        }
        if (hit && t0 < best_t) best_t = t0, best = it.key();
    }
    select(best);
}

json KitApp::part_op(const char *op, const json &extra) {
    KitDoc *d = doc();
    if (!d || d->selected.empty()) {
        status("select a part first");
        refresh_ui();
        return refused("id", "select a part first");
    }
    json o = extra;
    o["op"] = op;
    o["id"] = d->selected;
    return edit(json::array({o}));
}

void KitApp::view_preset(const String &name) {
    if (name == "front") yaw_ = 0, pitch_ = 0;
    else if (name == "side") yaw_ = 90, pitch_ = 0;
    else if (name == "top") pitch_ = -89;
    place_camera();
}

// The Duskwind kitbash keys (one op per press on the selection; modifiers match exactly).
bool KitApp::key(const Ref<InputEvent> &event) {
    auto *k = Object::cast_to<InputEventKey>(event.ptr());
    if (!k || !k->is_pressed() || k->is_echo()) return false;
    const bool cmd = k->is_ctrl_pressed() || k->is_meta_pressed(), shift = k->is_shift_pressed();
    const Key code = k->get_keycode();
    const double g = grid_;
    if (cmd) {
        if (code == KEY_S && !shift) save();
        else if (code == KEY_Z) undo(shift);
        else if (code == KEY_Y && !shift) undo(true);
        else if (code == KEY_D && !shift) part_op("duplicate");
        else return false;
        return true;
    }
    if (k->is_alt_pressed()) return false;
    switch (code) {
    case KEY_LEFT: part_op("move", {{"delta", {-g, 0, 0}}}); break;
    case KEY_RIGHT: part_op("move", {{"delta", {g, 0, 0}}}); break;
    case KEY_UP: part_op("move", {{"delta", {0, 0, -g}}}); break;
    case KEY_DOWN: part_op("move", {{"delta", {0, 0, g}}}); break;
    case KEY_PAGEUP: part_op("move", {{"delta", {0, g, 0}}}); break;
    case KEY_PAGEDOWN: part_op("move", {{"delta", {0, -g, 0}}}); break;
    case KEY_Q: part_op("rotate", {{"axis", "y"}, {"degrees", shift ? 15 : 90}}); break;
    case KEY_E: part_op("rotate", {{"axis", "y"}, {"degrees", shift ? -15 : -90}}); break;
    case KEY_M: if (shift) return false; part_op("mirror", {{"axis", "x"}}); break;
    case KEY_DELETE:
    case KEY_BACKSPACE: part_op("remove"); break;
    case KEY_ESCAPE: select(""); break;
    case KEY_T: turntable_ = !turntable_; refresh_ui(); break;
    case KEY_F: {
        KitDoc *d = doc();
        if (d && bounds_.contains(d->selected)) {
            const Vector3 lo = v3(bounds_[d->selected]["min"]), hi = v3(bounds_[d->selected]["max"]);
            frame(AABB(lo, hi - lo));
        } else show_current(true);
        break;
    }
    case KEY_1: view_preset("front"); break;
    case KEY_3: view_preset("side"); break;
    case KEY_7: view_preset("top"); break;
    default: return false;
    }
    return true;
}

} // namespace kitbash_app
