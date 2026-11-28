// kit_app_edit.cpp -- editing (docs/app.md "Editing"): the open documents, KitEdit ops as undo steps, the live preview
// of unsaved edits (an overlay data dir, kit_app.cpp open_builder), Save, picking, the selection box and the keys of
// the Duskwind kitbash editor (senchara docs/modding/kitbash-editor.md "Tools and keys").
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/input_event_key.hpp>
#include <godot_cpp/classes/input_event_mouse_button.hpp>
#include <godot_cpp/classes/input_event_mouse_motion.hpp>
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
    select(hit_part(at));
}

std::string KitApp::hit_part(const Vector2 &at, Vector3 *point) {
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
    if (point && !best.empty()) *point = o + dir * best_t;
    return best;
}

namespace {
// A component as the document keeps it: snapped noise off, and a whole number stays an integer where it was one
// (canonical text tells 1 from 1.0).
json component(double v, const json &old) {
    v = std::round(v * 1e6) / 1e6;
    if (old.is_number_integer() && v == std::floor(v)) return (int64_t)v;
    return v;
}
} // namespace

// Duskwind's KitViewport::drag_to: Move slides the part on the horizontal plane through the point grabbed, by whole
// grid steps in X / Z; Rotate turns it about Y by 15 degree steps (0.5 degree per pixel, right = clockwise from above).
// The drag is ONE undo step: its first change commits, later ones replace the document from the drag's start.
void KitApp::drag_to(const Vector2 &at) {
    KitDoc *d = doc();
    if (!d || !edit_) return;
    json part;
    for (const json &p : drag_base_.value("parts", json::array())) if (p.value("id", "") == drag_part_) part = p;
    if (part.is_null()) return;
    std::string key;
    json op = {{"op", "set_transform"}, {"id", drag_part_}};
    if (tool_ == "rotate") {
        const long steps = std::lround(-(at.x - press_at_.x) * 0.5 / 15.0);
        key = std::to_string(steps);
        json rot = part.value("rot", json::array({0, 0, 0}));
        rot[1] = component(rot[1].get<double>() + steps * 15.0, rot[1]);
        op["rot"] = rot;
    } else {
        const Vector3 o = camera_->project_ray_origin(at), dir = camera_->project_ray_normal(at);
        if (std::abs(dir.y) < 1e-6) return;
        const double t = (drag_anchor_.y - o.y) / dir.y;
        if (t < 0) return;
        const Vector3 delta = o + dir * t - drag_anchor_;
        const long sx = std::lround(delta.x / grid_), sz = std::lround(delta.z / grid_);
        key = std::to_string(sx) + "," + std::to_string(sz);
        json pos = part.value("at", json::array({0, 0, 0}));
        pos[0] = component(pos[0].get<double>() + sx * grid_, pos[0]);
        pos[2] = component(pos[2].get<double>() + sz * grid_, pos[2]);
        op["at"] = pos;
    }
    if (key == drag_key_) return;
    drag_key_ = key;
    const json r = edit_->apply(drag_base_, json::array({op}));
    if (!r.value("ok", false)) {
        const json &e = r["errors"];
        if (!e.empty()) status("refused: " + gstr(e[0].value("path", "")) + ": " + gstr(e[0].value("message", "")));
        refresh_ui();
        return;
    }
    if (!drag_sent_) d->commit(r["kit"]), drag_sent_ = true;
    else d->doc = r["kit"];
    after_edit();
}

// A dock tile's part (Duskwind's kb_place): the selection's material, else the kit's first part's (a piece keeps its
// own), and a starter value for each param with no default (KitScope.starter: 0.25 m, an int 1, an enum's first).
json KitApp::add_part(const String &kind, const std::string &id, const json &at) {
    KitDoc *d = doc();
    if (!d) return refused("", "open a kit first");
    json spec = {{kind == "pieces" ? "piece" : kind == "generators" ? "generator" : "primitive", id}};
    if (kind != "pieces") {
        std::string mat;
        for (const json &p : d->doc.value("parts", json::array())) {
            if (mat.empty() && p.contains("material")) mat = p["material"];
            if (p.value("id", "") == d->selected && p.contains("material")) { mat = p["material"]; break; }
        }
        if (mat.empty() && !palette_.value("materials", json::array()).empty()) mat = palette_["materials"][0];
        spec["material"] = mat;
        const json schema = palette_.value(cstr(kind), json::object()).value(id, json::object());
        json params = json::object();
        for (auto it = schema.begin(); it != schema.end(); ++it) {
            if (it->contains("default")) continue;
            const std::string ty = it->value("type", "");
            if (ty == "int") params[it.key()] = 1;
            else if (ty == "enum" && it->contains("values")) params[it.key()] = (*it)["values"][0];
            else if (ty == "vec3") params[it.key()] = {0.25, 0.25, 0.25};
            else if (ty == "vec2") params[it.key()] = {0.25, 0.25};
            else if (ty == "bool") params[it.key()] = false;
            else params[it.key()] = 0.25;
        }
        if (!params.empty()) spec["params"] = params;
    }
    if (!at.is_null()) spec["at"] = at;
    return edit(json::array({{{"op", "add_part"}, {"spec", spec}}}));
}

// The click meets the ground (y = 0), snapped to the grid in X / Z; the tile stays armed on a refusal.
void KitApp::place_armed(const Vector2 &at) {
    const Vector3 o = camera_->project_ray_origin(at), dir = camera_->project_ray_normal(at);
    if (dir.y > -1e-6) { status("click on the ground to place " + armed_id_); refresh_ui(); return; }
    const Vector3 p = o + dir * (-o.y / dir.y);
    const json pos = {component(std::lround(p.x / grid_) * grid_, 0.0), 0, component(std::lround(p.z / grid_) * grid_, 0.0)};
    const json r = add_part(armed_kind_, cstr(armed_id_), pos);
    if (r.value("ok", false)) armed_id_ = String(), refresh_ui();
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

// --check-drag (bin/build.sh app --test): a Move drag and a Rotate drag on the part under the middle of the first
// part's box, sent as mouse events through _unhandled_input. Each must change the part by whole grid steps / 15 degree
// steps and add exactly ONE undo step; two undos must give back the document. Prints why it fails.
bool KitApp::check_drag() {
    KitDoc *d = doc();
    if (!d || bounds_.empty()) { UtilityFunctions::printerr("kit_app: drag check: no kit with part bounds"); return false; }
    auto fail = [](const String &why) { UtilityFunctions::printerr("kit_app: drag check: ", why); return false; };
    auto mouse = [&](const Vector2 &at, bool down) {
        Ref<InputEventMouseButton> e;
        e.instantiate();
        e->set_button_index(MOUSE_BUTTON_LEFT), e->set_position(at), e->set_pressed(down);
        _unhandled_input(e);
    };
    auto move = [&](const Vector2 &from, const Vector2 &to) {
        for (int i = 1; i <= 10; ++i) {
            Ref<InputEventMouseMotion> e;
            e.instantiate();
            e->set_position(from.lerp(to, i / 10.0)), e->set_relative((to - from) / 10.0);
            _unhandled_input(e);
        }
    };
    auto part_of = [&](const std::string &id) {
        for (const json &p : d->doc.value("parts", json::array())) if (p.value("id", "") == id) return p;
        return json();
    };
    auto grab = [&](std::string &id) {   // the middle of the first part's box, and the part the ray meets there
        const json &b = bounds_.begin().value();
        const Vector2 at = camera_->unproject_position((v3(b["min"]) + v3(b["max"])) * 0.5);
        id = hit_part(at);
        return at;
    };
    const json original = d->doc;
    const size_t undo0 = d->undo.size();
    std::string id;
    tool_ = "move";
    Vector2 at = grab(id);
    if (id.empty()) return fail("no part under the first part's middle");
    const json before = part_of(id).value("at", json::array({0, 0, 0}));
    mouse(at, true), move(at, at + Vector2(240, 60)), mouse(at + Vector2(240, 60), false);
    const json after = part_of(id).value("at", json::array({0, 0, 0}));
    if (d->undo.size() != undo0 + 1) return fail(vformat("Move left %d undo steps, not 1", (int64_t)(d->undo.size() - undo0)));
    if (after == before || after[1] != before[1]) return fail("Move did not slide " + gstr(id) + " on the ground plane: " + gstr(after.dump()));
    for (int i : {0, 2}) {
        const double steps = (after[i].get<double>() - before[i].get<double>()) / grid_;
        if (std::abs(steps - std::round(steps)) > 1e-6) return fail("Move is off the grid: " + gstr(after.dump()));
    }
    tool_ = "rotate";
    at = grab(id);
    const json rot0 = part_of(id).value("rot", json::array({0, 0, 0}));
    mouse(at, true), move(at, at + Vector2(60, 0)), mouse(at + Vector2(60, 0), false);   // 60 px right = -30 degrees
    const json rot1 = part_of(id).value("rot", json::array({0, 0, 0}));
    if (d->undo.size() != undo0 + 2) return fail("Rotate did not add exactly one undo step");
    if (std::abs(rot1[1].get<double>() - (rot0[1].get<double>() - 30)) > 1e-6) return fail("Rotate gave " + gstr(rot1.dump()));
    undo(false), undo(false);
    if (d->doc != original) return fail("two undos did not restore the document");
    UtilityFunctions::print("kit_app: drag check: moved ", gstr(id), " ", gstr(before.dump()), " -> ", gstr(after.dump()),
                            ", turned ", gstr(rot0.dump()), " -> ", gstr(rot1.dump()));
    return true;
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
    case KEY_V: tool_ = "select"; refresh_ui(); break;
    case KEY_G: tool_ = "move"; refresh_ui(); break;
    case KEY_R: tool_ = "rotate"; refresh_ui(); break;
    case KEY_F5: reload(); show_current(false); break;   // Hot-reload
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
    case KEY_ESCAPE:
        if (!armed_id_.is_empty()) armed_id_ = String(), status("disarmed"), refresh_ui();   // Duskwind's kb_disarm
        else select("");
        break;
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
