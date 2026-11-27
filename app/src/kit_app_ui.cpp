// kit_app_ui.cpp -- the panels, in the Duskwind kitbash editor's arrangement (senchara docs/modding/kitbash-editor.md;
// the mapping is docs/app.md "The window"): a toolbar on top, the outline on the left, the viewport hole in the middle
// (pointer-events: none, so the 3D view gets the mouse), the inspector on the right, a status bar. A LoomUI document
// tree built in C++ on every change (Tapestry's hud.cpp idiom), styled by res://ui/app.css; its events come back
// through the surface's "command" signal.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }

Dictionary node(const char *tag, const String &cls, const String &text = String(), const Array &kids = Array()) {
    Dictionary props, n;
    props["class"] = cls;
    if (!text.is_empty()) props["text"] = text;
    n["t"] = tag;
    n["props"] = props;
    n["children"] = kids;
    return n;
}
Dictionary div(const String &cls, const Array &kids = Array()) { return node("div", cls, String(), kids); }
Dictionary txt(const String &cls, const String &text) { return node("div", cls, text); }
Dictionary handler(const String &ev, const String &arg) {
    Dictionary h, args;
    args["arg"] = arg;
    h["event"] = ev;
    h["args"] = args;
    return h;
}
Dictionary button(const String &cls, const String &text, const String &ev, const String &arg = String()) {
    Dictionary n = node("button", cls, text), on;
    on["press"] = handler(ev, arg);
    n["on"] = on;
    return n;
}
// An inspector field: committed on Enter or blur (Loom's `commit`), never per keystroke (an edit rebuilds the kit).
Dictionary field(const String &cls, const String &value, const String &name) {
    Dictionary n = node("input", cls), on;
    Dictionary p = n["props"];
    p["value"] = value;
    on["commit"] = handler("field", name);
    n["on"] = on;
    return n;
}
Dictionary row(const String &label, const Array &kids) {
    Array all;
    all.push_back(txt("k", label));
    all.append_array(kids);
    return div("prop", all);
}
// Keys are paths, so a widget keeps its identity across rebuilds.
void keys(Dictionary &n, const String &path) {
    n["key"] = path;
    Array kids = n["children"];
    for (int i = 0; i < kids.size(); i++) {
        Dictionary c = kids[i];
        keys(c, path + String(".") + String::num_int64(i));
    }
}
// A value as the field shows it: a string bare, anything else as its JSON ("2.0" stays "2.0").
String shown(const json &v) {
    if (v.is_null()) return String();
    if (v.is_string()) return gstr(v.get<std::string>());
    return gstr(v.dump());
}
std::string kind_of(const json &part) {
    for (const char *k : {"primitive", "generator", "piece"})
        if (part.contains(k) && part[k].is_string()) return part[k].get<std::string>();
    return "?";
}
// One schema row (KitSchema field) -> its widgets: bool a toggle, enum chips, vec2 / vec3 one field per component,
// list read-only, anything else one field. `name` is the field's event name (`p.<key>` / `tp.<key>`).
Array param_widgets(const json &f, const json &value, const String &name) {
    Array w;
    const std::string type = f.value("type", "");
    if (type == "bool") w.push_back(button(value.is_boolean() && value.get<bool>() ? "tog on" : "tog",
                                           value.is_boolean() && value.get<bool>() ? "true" : "false", "toggle", name));
    else if (type == "enum" && f.contains("values") && f["values"].is_array()) {
        Array chips;
        for (const json &v : f["values"]) {
            const String s = shown(v);
            chips.push_back(button(v == value ? "chip on" : "chip", s, "enum", name + String("|") + s));
        }
        w.push_back(div("chips", chips));
    } else if ((type == "vec2" || type == "vec3") && value.is_array()) {
        Array comps;
        for (size_t i = 0; i < value.size(); ++i) comps.push_back(field("num", shown(value[i]), name + String(".") + String::num_int64(i)));
        w.push_back(div("vec", comps));
    } else if (type == "list") w.push_back(txt("v", gstr(value.dump())));
    else w.push_back(field("val", shown(value), name));
    return w;
}
} // namespace

void KitApp::make_ui() {
    auto *layer = memnew(CanvasLayer);
    add_child(layer);
    ui_ = memnew(LoomWidgetSurface);
    ui_->set_name("Panels");
    ui_->set_panel("panels");
    ui_->set_mode("document");
    ui_->configure_document(FileAccess::get_file_as_string("res://ui/app.css"), Dictionary());
    Dictionary boot = div("app");
    keys(boot, "boot");
    ui_->submit_document(boot);   // a document source needs an initial tree before it boots
    ui_->set_mouse_filter(Control::MOUSE_FILTER_IGNORE);
    layer->add_child(ui_);
    ui_->connect("command", Callable(this, "on_command"));

    night_slider_ = memnew(HSlider);
    night_slider_->set_min(0);
    night_slider_->set_max(1);
    night_slider_->set_step(0.01);
    night_slider_->set_value(night_);
    night_slider_->set_custom_minimum_size(Vector2(120, 20));
    night_slider_->set_h_size_flags(Control::SIZE_EXPAND_FILL);
    night_slider_->connect("value_changed", Callable(this, "on_night"));
    ui_->register_host_control("night", night_slider_);
}

void KitApp::_exit_tree() {
    // Loom detaches a host control and never frees it: the slider is ours
    if (night_slider_ && !night_slider_->get_parent()) memdelete(night_slider_);
    night_slider_ = nullptr;
}

void KitApp::refresh_ui() {
    if (!ui_) return;
    KitDoc *d = plan_.is_empty() ? doc() : nullptr;

    // ---- toolbar (Duskwind's editor toolbar: document actions, part tools, the grid step, the camera)
    Array tb;
    tb.push_back(txt("brand", "Kitbash"));
    tb.push_back(button(d && d->dirty() ? "tool hot" : "tool", "Save", "save"));
    tb.push_back(button("tool", "Undo", "undo"));
    tb.push_back(button("tool", "Redo", "redo"));
    tb.push_back(button("tool", "Rebuild", "rebuild"));
    tb.push_back(txt("sep", "|"));
    tb.push_back(button("tool", "Mirror", "mirror"));
    tb.push_back(button("tool", "Duplicate", "duplicate"));
    tb.push_back(button("tool", "Delete", "delete"));
    tb.push_back(txt("sep", "grid"));
    for (const char *g : {"0.05", "0.1", "0.25", "0.5"})
        tb.push_back(button(String(g).to_float() == grid_ ? "chip on" : "chip", g, "grid", g));
    tb.push_back(txt("sep", "|"));
    tb.push_back(button("tool", "Frame", "frame"));
    for (const char *v : {"front", "side", "top"}) tb.push_back(button("tool", String(v).capitalize(), "view", v));
    tb.push_back(button(turntable_ ? "tool on" : "tool", "Turntable", "turntable"));
    tb.push_back(txt("sep", "night"));
    Dictionary host = node("host", "night");
    Dictionary hp = host["props"];
    hp["name"] = "night";
    tb.push_back(host);

    // ---- outline (Duskwind's Outline + document tabs: open documents, data, styles, kits with the open kit's
    // parts under it, plans)
    Array ol;
    bool any_doc = false;
    Array docs;
    for (const auto &[id, x] : docs_) {
        if (!x.dirty() && id != kit_) continue;
        any_doc = true;
        docs.push_back(button(id == kit_ ? "item on" : "item", (x.dirty() ? "* " : "  ") + id, "kit", id));
    }
    if (any_doc) {
        ol.push_back(txt("head", "Documents"));
        ol.append_array(docs);
    }
    ol.push_back(txt("head", "Data"));
    for (const std::string &dir : dirs_) ol.push_back(txt("dir", gstr(dir)));
    ol.push_back(txt("head", "Style"));
    Array styles;
    styles.push_back(button(style_.is_empty() ? "chip on" : "chip", "default", "style", ""));
    for (const String &s : styles_) styles.push_back(button(s == style_ ? "chip on" : "chip", s, "style", s));
    ol.push_back(div("chips", styles));
    ol.push_back(txt("head", "Kits"));
    Dictionary filter = node("input", "filter");
    Dictionary fp = filter["props"], on, ch;
    fp["value"] = filter_;
    fp["placeholder"] = "filter kits";
    ch["event"] = "filter";
    on["change"] = ch;
    filter["on"] = on;
    ol.push_back(filter);
    Array list;
    const String f = filter_.to_lower();
    for (const String &k : kits_) {
        if (!f.is_empty() && !k.to_lower().contains(f) && k != kit_) continue;
        list.push_back(button(k == kit_ ? "item on" : "item", k, "kit", k));
        if (k != kit_ || !d) continue;
        for (const json &p : d->doc.value("parts", json::array())) {   // the part tree
            const String pid = gstr(p.value("id", ""));
            list.push_back(button(cstr(pid) == d->selected ? "part on" : "part", pid + String("  ") + gstr(kind_of(p)), "part", pid));
        }
    }
    list.push_back(txt("head", "Town plans"));
    for (const auto &t : plans_.towns) list.push_back(button(gstr(t.id) == plan_ ? "item on" : "item", gstr(t.id), "plan", gstr(t.id)));
    list.push_back(txt("head", "Town layouts"));
    for (const auto &l : plans_.layouts) list.push_back(button(gstr(l.id) == plan_ ? "item on" : "item", gstr(l.id), "plan", gstr(l.id)));
    list.push_back(txt("head", "Room plans"));
    for (const auto &r : plans_.rooms) list.push_back(button(gstr(r.id) == plan_ ? "item on" : "item", gstr(r.id), "plan", gstr(r.id)));
    ol.push_back(div("list", list));

    // ---- inspector (Duskwind's Inspector: the Kit group, a selected part's Part group, an instance's Template group;
    // the asset dock's "place a piece / primitive / generator" as an Add part palette)
    Array in;
    if (!plan_.is_empty()) {
        in.push_back(txt("head", "Plan"));
        in.push_back(row("id", Array::make(txt("v", plan_))));
        in.push_back(txt("note", "Plans are read-only here: edit the plan JSON, then Rebuild."));
    } else if (d) {
        const json &k = d->doc;
        in.push_back(txt("head", "Kit"));
        in.push_back(row("id", Array::make(txt("v", gstr(d->id)))));
        const String file = gstr(d->file);   // <mod dir>/kits/<file>: the whole path is in kb_state and the status bar on save
        in.push_back(row("file", Array::make(txt("v", file.get_base_dir().get_base_dir().get_file() + "/kits/" + file.get_file()))));
        const json parts = k.value("parts", json::array());
        in.push_back(row("parts", Array::make(txt("v", String::num_int64(parts.size())))));
        in.push_back(row("triangles", Array::make(txt("v", String::num_int64(triangles_)))));
        String outs;
        const json outputs = k.value("outputs", json::object());
        for (auto it = outputs.begin(); it != outputs.end(); ++it) outs += (outs.is_empty() ? "" : ", ") + gstr(it.key());
        in.push_back(row("outputs", Array::make(txt("v", outs.is_empty() ? String("(template: none)") : outs))));
        in.push_back(row("state", Array::make(txt("v", d->dirty() ? String("unsaved edits") : String("saved")))));
        if (d->hand_formatted()) in.push_back(txt("note", "Hand-formatted file: Save rewrites it in canonical form."));
        const json *part = nullptr;
        for (const json &p : parts) if (p.value("id", "") == d->selected) part = &p;
        if (part) {
            in.push_back(txt("head", "Part"));
            in.push_back(row("id", Array::make(txt("v", gstr(d->selected)))));
            in.push_back(row("kind", Array::make(txt("v", gstr(kind_of(*part))))));
            for (const char *t : {"at", "rot"}) {
                const json v = part->value(t, json::array({0, 0, 0}));
                Array comps;
                for (int i = 0; i < 3; ++i) comps.push_back(field("num", shown(v[i]), String(t) + "." + String::num_int64(i)));
                in.push_back(row(t, Array::make(div("vec", comps))));
            }
            in.push_back(row("material", Array::make(field("val", shown(part->value("material", json())), "material"))));
            const json schema = edit_->part_schema(*part);
            const json params = part->value("params", json::object());
            for (auto it = schema.begin(); it != schema.end(); ++it) {
                const json v = params.contains(it.key()) ? params[it.key()] : it->value("default", json());
                in.push_back(row(gstr(it.key()), param_widgets(*it, v, "p." + gstr(it.key()))));
            }
        } else if (k.contains("template")) {
            in.push_back(txt("head", "Template"));
            in.push_back(row("template", Array::make(txt("v", shown(k["template"])))));
            const json schema = edit_->template_schema(k);
            const json params = k.value("params", json::object());
            for (auto it = schema.begin(); it != schema.end(); ++it) {
                const json v = params.contains(it.key()) ? params[it.key()] : it->value("default", json());
                in.push_back(row(gstr(it.key()), param_widgets(*it, v, "tp." + gstr(it.key()))));
            }
        } else in.push_back(txt("note", "Click a part (viewport or outline) to edit it."));
        if (!k.contains("template")) {
            in.push_back(txt("head", "Add part"));
            for (const char *kind : {"primitives", "generators", "pieces"}) {
                Array chips;
                const json &src = palette_.value(kind, json());
                auto add = [&](const std::string &id) { chips.push_back(button("chip", gstr(id), "add", String(kind) + "|" + gstr(id))); };
                if (src.is_object()) for (auto it = src.begin(); it != src.end(); ++it) add(it.key());
                else if (src.is_array()) for (const json &id : src) add(id.get<std::string>());
                in.push_back(txt("sub", kind));
                in.push_back(div("chips", chips));
            }
        }
    }

    // ---- status bar
    Array sb;
    sb.push_back(txt("msg", status_));
    String right = vformat("grid %s m", grid_);
    if (d && !d->selected.empty()) right += String(" | ") + gstr(d->selected);
    if (d && d->dirty()) right += String(" | unsaved");
    if (mcp_on_) right += String(" | MCP");
    sb.push_back(txt("info", right));

    Array middle;
    middle.push_back(div("outline", ol));
    middle.push_back(div("hole"));
    middle.push_back(div("inspector", Array::make(div("scroll", in))));
    Array root;
    root.push_back(div("toolbar", tb));
    root.push_back(div("middle", middle));
    root.push_back(div("statusbar", sb));
    Dictionary tree = div("app", root);
    keys(tree, "app");
    ui_->submit_document(tree);
}

// A committed inspector field -> one KitEdit op on the document (Duskwind: every inspector write is set_transform,
// set_material, set_param or set_instance_param). Text parses as JSON, else it is a string; empty = the default.
void KitApp::on_field(const String &name, const String &text) {
    KitDoc *d = doc();
    if (!d) return;
    json value;
    const std::string t = cstr(text.strip_edges());
    if (!t.empty()) {
        value = json::parse(t, nullptr, false);
        if (value.is_discarded()) value = t;
    }
    const PackedStringArray bits = name.split(".");
    const String head = bits[0];
    json part;
    for (const json &p : d->doc.value("parts", json::array())) if (p.value("id", "") == d->selected) part = p;
    // a whole number typed over a float keeps the float (`2` over `2.0` is still `2.0`: canonical text tells them apart)
    auto keep = [](const json &old, json v) {
        if (old.is_number_float() && v.is_number_integer()) return json(v.get<double>());
        return v;
    };
    json op;
    if (head == "at" || head == "rot") {
        json v = part.value(cstr(head), json::array({0, 0, 0}));
        const int i = bits[1].to_int();
        if (!value.is_number()) { status(head + String(": expected a number")); refresh_ui(); return; }
        v[i] = keep(v[i], value);
        op = {{"op", "set_transform"}, {"id", d->selected}, {cstr(head), v}};
    } else if (head == "material") op = {{"op", "set_material"}, {"id", d->selected}, {"material", value}};
    else if (head == "p" || head == "tp") {
        const std::string key = cstr(bits[1]);
        const json schema = head == "p" ? edit_->part_schema(part) : edit_->template_schema(d->doc);
        const json params = head == "p" ? part.value("params", json::object()) : d->doc.value("params", json::object());
        const json old = params.contains(key) ? params[key] : schema.value(key, json::object()).value("default", json());
        const std::string type = schema.value(key, json::object()).value("type", "");
        if ((type == "string" || type == "color") && !t.empty()) value = t;   // never re-typed as a number
        if (bits.size() > 2 && old.is_array()) {   // one vec component
            json v = old;
            const int i = bits[2].to_int();
            if (i < 0 || i >= (int)v.size()) return;
            v[i] = keep(v[i], value);
            value = v;
        } else if (!value.is_null()) value = keep(old, value);
        op = head == "p" ? json{{"op", "set_param"}, {"id", d->selected}, {"key", key}, {"value", value}}
                         : json{{"op", "set_instance_param"}, {"key", key}, {"value", value}};
    } else return;
    edit(json::array({op}));
}

void KitApp::on_command(const Dictionary &cmd) {
    const String ev = cmd.get("event", String());
    const Dictionary args = cmd.get("args", Dictionary());
    const String arg = args.get("arg", String());
    if (ev == "filter") {
        filter_ = cmd.get("value", String());
        refresh_ui();
    } else if (ev == "kit") show_kit(arg);
    else if (ev == "plan") show_plan(arg);
    else if (ev == "part") select(cstr(arg));
    else if (ev == "style") {
        style_ = arg;
        show_current(true);
    } else if (ev == "rebuild") {
        reload();
        show_current(false);
    } else if (ev == "save") save();
    else if (ev == "undo") undo(false);
    else if (ev == "redo") undo(true);
    else if (ev == "mirror") part_op("mirror", {{"axis", "x"}});
    else if (ev == "duplicate") part_op("duplicate");
    else if (ev == "delete") part_op("remove");
    else if (ev == "grid") { grid_ = arg.to_float(); refresh_ui(); }
    else if (ev == "frame") show_current(true);
    else if (ev == "view") view_preset(arg);
    else if (ev == "turntable") { turntable_ = !turntable_; refresh_ui(); }
    else if (ev == "field") on_field(arg, cmd.get("value", String()));
    else if (ev == "toggle" || ev == "enum") {
        String name = arg, value;
        if (ev == "enum") name = arg.get_slice("|", 0), value = arg.substr(name.length() + 1);
        else {   // flip the shown value
            KitDoc *d = doc();
            if (!d) return;
            const PackedStringArray bits = arg.split(".");
            const std::string key = cstr(bits[1]);
            json shown_v;
            if (bits[0] == "tp") {
                const json p = d->doc.value("params", json::object());
                shown_v = p.contains(key) ? p[key] : edit_->template_schema(d->doc).value(key, json::object()).value("default", json());
            } else
                for (const json &p : d->doc.value("parts", json::array()))
                    if (p.value("id", "") == d->selected) {
                        const json pp = p.value("params", json::object());
                        shown_v = pp.contains(key) ? pp[key] : edit_->part_schema(p).value(key, json::object()).value("default", json());
                    }
            value = shown_v.is_boolean() && shown_v.get<bool>() ? "false" : "true";
        }
        on_field(name, value);
    } else if (ev == "add") {
        KitDoc *d = doc();
        if (!d) return;
        const String kind = arg.get_slice("|", 0);
        const std::string id = cstr(arg.substr(kind.length() + 1));
        json spec = {{kind == "pieces" ? "piece" : kind == "generators" ? "generator" : "primitive", id}};
        if (kind != "pieces") {   // the selection's material, else the kit's first part's (Duskwind's placement rule)
            std::string mat;
            for (const json &p : d->doc.value("parts", json::array())) {
                if (mat.empty() && p.contains("material")) mat = p["material"];
                if (p.value("id", "") == d->selected && p.contains("material")) { mat = p["material"]; break; }
            }
            if (mat.empty() && !palette_.value("materials", json::array()).empty()) mat = palette_["materials"][0];
            spec["material"] = mat;
            // a starter value for each param with no default (Duskwind's KitScope.starter: 0.25 m, an int 1, an enum's first)
            const json schema = palette_[cstr(kind)].value(id, json::object());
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
        edit(json::array({{{"op", "add_part"}, {"spec", spec}}}));
    }
}

} // namespace kitbash_app
