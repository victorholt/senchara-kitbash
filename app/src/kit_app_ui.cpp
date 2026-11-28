// kit_app_ui.cpp -- the panels: the Duskwind editor's KITBASH workspace (senchara game/data/mods/editor/ui/components:
// EdShell, EdTop, EdRail, EdToolbar, EdViewport, EdDock, EdOutline, EdInspector, EdStatus; the mapping is docs/app.md
// "The window"). A header (brand, crumb, document tabs, search, Hot-reload), the icon rail, the toolbar, the viewport
// hole (pointer-events: none, so the 3D view gets the mouse) with its chips, the asset dock under it, the KITS tree and
// the INSPECTOR on the right, the status bar. A LoomUI document tree built in C++ on every change (Tapestry's hud.cpp
// idiom), styled by res://ui/app.css; its events come back through the surface's "command" signal.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/dir_access.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/classes/project_settings.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>

#include <algorithm>
#include <filesystem>
#include <set>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }

Dictionary el(const char *tag, const String &cls, const Array &kids = Array()) {
    Dictionary props, n;
    props["class"] = cls;
    n["t"] = tag;
    n["props"] = props;
    n["children"] = kids;
    return n;
}
Dictionary div(const String &cls, const Array &kids = Array()) { return el("div", cls, kids); }
Dictionary span(const String &cls, const String &text) {
    Dictionary n = el("span", cls);
    Dictionary p = n["props"];
    p["text"] = text;
    return n;
}
Dictionary prop(Dictionary n, const char *key, const Variant &v) {
    Dictionary p = n["props"];
    p[key] = v;
    return n;
}
// An editor icon (app/ui/icons: senchara's editor icons), tinted by `color` like the design's .ed-ic.
Dictionary icon(const String &name, const String &cls = "ic sm") { return prop(el("img", cls), "src", "icons:" + name + ".svg"); }
Dictionary handler(const String &ev, const String &arg) {
    Dictionary h, args;
    args["arg"] = arg;
    h["event"] = ev;
    h["args"] = args;
    return h;
}
Dictionary btn(const String &cls, const Array &kids, const String &ev, const String &arg = String(), const String &tip = String()) {
    Dictionary n = el("button", cls, kids), on;
    on["press"] = handler(ev, arg);
    n["on"] = on;
    if (!tip.is_empty()) n = prop(n, "data-tip", tip);
    return n;
}
// A text field: `commit` (Enter or blur) for an inspector field -- never per keystroke, an edit rebuilds the kit --
// `change` for a filter.
Dictionary input(const String &cls, const String &value, const String &ev, const String &arg, bool live = false,
                 const String &placeholder = String()) {
    Dictionary n = prop(el("input", cls), "value", value), on;
    if (!placeholder.is_empty()) n = prop(n, "placeholder", placeholder);
    on[live ? "change" : "commit"] = handler(ev, arg);
    n["on"] = on;
    return n;
}
// The design's 2px accent bar (the ::before / ::after of a selected row, an active tab, the rail's active editor)
Dictionary bar(const String &cls) { return div("bar " + cls); }
// Keys are paths, so a widget keeps its identity across rebuilds; a node that names its own key keeps it (a dock tile:
// `tile:<kind>|<id>`, which the thumbnails look up on screen).
void keys(Dictionary &n, const String &path) {
    if (!n.has("key")) n["key"] = path;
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
String mod_of(const String &id) { return id.contains(":") ? id.get_slice(":", 0) : String("(none)"); }

// EdProp: a label and its control(s)
Dictionary prop_row(const String &label, const Array &controls) {
    Array all;
    all.push_back(div("k", Array::make(span("", label))));
    all.append_array(controls);
    return div("prop", all);
}
// EdRef: a read-only value and its chevron
Dictionary ref_row(const String &label, const String &value) {
    return prop_row(label, Array::make(div("inp ref", Array::make(span("v", value))), div("go", Array::make(icon("chev-right")))));
}
// One schema row (KitSchema field) -> its widgets: bool a toggle, enum a segmented choice, vec2 / vec3 one field per
// component, list read-only, anything else one field. `name` is the field's event name (`p.<key>` / `tp.<key>`).
Array param_widgets(const json &f, const json &value, const String &name) {
    Array w;
    const std::string type = f.value("type", "");
    if (type == "bool") {
        const bool on = value.is_boolean() && value.get<bool>();
        w.push_back(btn(on ? "tog on" : "tog", Array::make(div("knob")), "toggle", name));
    } else if (type == "enum" && f.contains("values") && f["values"].is_array()) {
        Array opts;
        for (const json &v : f["values"]) {
            const String s = shown(v);
            opts.push_back(btn(v == value ? "seg-opt on" : "seg-opt", Array::make(span("", s)), "enum", name + String("|") + s));
        }
        w.push_back(div("seg", opts));
    } else if ((type == "vec2" || type == "vec3") && value.is_array()) {
        Array comps;
        for (size_t i = 0; i < value.size(); ++i)
            comps.push_back(input("inp num", shown(value[i]), "field", name + String(".") + String::num_int64(i)));
        w.push_back(div("vec", comps));
    } else if (type == "list") w.push_back(div("inp ref", Array::make(span("v", gstr(value.dump())))));
    else w.push_back(input("inp", shown(value), "field", name));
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
    // image roots: the editor icons, the thumbnail cache, and each data dir (a material's baked PNG)
    Dictionary roots;
    roots["icons"] = ProjectSettings::get_singleton()->globalize_path("res://ui/icons");
    DirAccess::make_dir_recursive_absolute(cache_dir_.path_join("thumbs"));
    roots["thumbs"] = cache_dir_.path_join("thumbs");
    for (size_t i = 0; i < dirs_.size(); ++i) roots["data" + String::num_int64(i)] = gstr(dirs_[i]);
    ui_->configure_document(FileAccess::get_file_as_string("res://ui/app.css"), roots);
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
    night_slider_->set_custom_minimum_size(Vector2(110, 16));
    night_slider_->connect("value_changed", Callable(this, "on_night"));
    ui_->register_host_control("night", night_slider_);
}

void KitApp::_exit_tree() {
    jobs_.stop();   // running builds finish, then every worker is joined
    if (lib_load_.valid()) lib_load_.wait();
    // Loom detaches a host control and never frees it: the slider is ours
    if (night_slider_ && !night_slider_->get_parent()) memdelete(night_slider_);
    night_slider_ = nullptr;
}

void KitApp::open_tab(const String &id) {
    if (std::find(tabs_.begin(), tabs_.end(), id) == tabs_.end()) tabs_.push_back(id);
}

void KitApp::refresh_ui() {
    if (!ui_) return;
    KitDoc *d = plan_.is_empty() ? doc() : nullptr;
    const String current = plan_.is_empty() ? kit_ : plan_;
    const Vector2 vs = get_viewport()->get_visible_rect().size;

    // ---- header (EdTop): brand, crumb, the document tabs (‹ › slide the strip), search, Hot-reload
    Array top;
    top.push_back(div("brand", Array::make(div("mark", Array::make(div("mark-in"))), span("brand-name", "KITBASH"),
                                           div("tag amber", Array::make(span("", "Editor"))))));
    String dir_name = dirs_.empty() ? String("core") : gstr(dirs_[0]).get_file();
    if (d)   // the data dir the shown kit came from
        for (const std::string &dir : dirs_)
            if (d->file.rfind(dir + "/", 0) == 0) dir_name = gstr(dir).get_file();
    top.push_back(div("crumb", Array::make(span("lead", "Data"), span("lead dim", "/"), span("b", dir_name),
                                           div("tag", Array::make(span("", gstr(kitbash::version())))))));
    const int fit = std::max(1, (int)((vs.x - 1160) / 235));   // the tabs the strip has room for
    const int cur_i = (int)(std::find(tabs_.begin(), tabs_.end(), current) - tabs_.begin());
    static String last_current;   // scroll the strip to a newly shown document only, so the arrows stick
    if (current != last_current && cur_i < (int)tabs_.size()) {
        if (cur_i < tab_first_) tab_first_ = cur_i;
        if (cur_i >= tab_first_ + fit) tab_first_ = cur_i - fit + 1;
        last_current = current;
    }
    tab_first_ = std::clamp(tab_first_, 0, std::max(0, (int)tabs_.size() - 1));
    Array tabs;
    for (int i = tab_first_; i < (int)tabs_.size() && i < tab_first_ + fit; ++i) {
        const String &id = tabs_[i];
        const bool is_plan = !catalog_.kits.count(cstr(id));
        String label = id;
        if (!is_plan) label = gstr(catalog_.kits[cstr(id)].file).get_file();   // Duskwind labels a tab by its file
        auto it = docs_.find(id);
        Array kids;
        if (id == current) kids.push_back(bar("top"));
        kids.push_back(icon(is_plan ? "file" : "cube"));
        kids.push_back(span("", label));
        if (it != docs_.end() && it->second.dirty()) kids.push_back(div("dot"));
        kids.push_back(btn("x", Array::make(span("", String::utf8("×"))), "tabclose", id));
        tabs.push_back(btn(id == current ? "doctab on" : "doctab", kids, "tab", id));
    }
    Array tabbar;
    if (tab_first_ > 0 || (int)tabs_.size() > fit) tabbar.push_back(btn("tabs-arrow left", Array::make(icon("chev-left")), "tabscroll", "-1"));
    tabbar.push_back(div("doctabs", tabs));
    if (tab_first_ > 0 || (int)tabs_.size() > fit) tabbar.push_back(btn("tabs-arrow right", Array::make(icon("chev-right")), "tabscroll", "1"));
    top.push_back(div("tabsbar", tabbar));
    Array actions;
    Dictionary search = input("", search_, "search", "", true, "Search kits and plans (Enter opens)");
    Dictionary son = search["on"];
    son["commit"] = handler("searchgo", "");
    actions.push_back(div("search top-search", Array::make(icon("search"), search)));
    actions.push_back(btn("btn", Array::make(icon("reload"), span("", "Hot-reload"), div("kbd", Array::make(span("", "F5")))),
                          "rebuild", "", "Re-read every data dir (F5)"));
    top.push_back(div("actions", actions));

    // ---- rail (EdRail): the workspaces; only Kitbash lives in this app
    Array rail;
    const char *rails[][2] = {{"ed-building", "Buildings"}, {"ed-rig", "Rigs"}, {"ik", "Characters"}, {"mood", "Portraits"},
                              {"curve", "Animation"}, {"ed-kitbash", "Kitbash"}, {"ed-world", "World"}};
    for (auto &r : rails) {
        const bool on = String(r[1]) == "Kitbash";
        Array kids;
        if (on) kids.push_back(bar("rail-bar"));
        kids.push_back(icon(r[0], "ic md"));
        rail.push_back(btn(on ? "rail-btn on" : "rail-btn off", kids, "rail", r[1],
                           on ? String("Kitbash") : String(r[1]) + " (not in the kit app)"));
    }

    // ---- toolbar (EdToolbar, senchara editors/kitbash.lua's tools): Select / Move / Rotate, the grid steps, Mirror,
    // Duplicate, Delete, Turntable; Undo / Redo / Save on the right
    Array tb;
    tb.push_back(span("kicker", "Kitbash"));
    tb.push_back(div("tsep"));
    const char *tools[][4] = {{"select", "select", "Select", "V"}, {"move", "move", "Move", "G"}, {"rotate", "rotate", "Rotate", "R"}};
    for (auto &t : tools)
        tb.push_back(btn(tool_ == t[0] ? "tool on" : "tool", Array::make(icon(t[1])), "tool", t[0], String(t[2]) + " (" + t[3] + ")"));
    tb.push_back(div("tsep"));
    for (const char *g : {"0.05", "0.1", "0.25", "0.5"})
        tb.push_back(btn(String(g).to_float() == grid_ ? "tool on" : "tool", Array::make(icon("grid")), "grid", g, String("Grid ") + g + " m"));
    tb.push_back(div("tsep"));
    tb.push_back(btn("tool", Array::make(icon("mirror")), "mirror", "", "Mirror X (M)"));
    tb.push_back(btn("tool", Array::make(icon("plus")), "duplicate", "", "Duplicate (Ctrl/Cmd+D)"));
    tb.push_back(btn("tool", Array::make(icon("x")), "delete", "", "Delete (Delete / Backspace)"));
    tb.push_back(div("tsep"));
    tb.push_back(btn(turntable_ ? "tool on" : "tool", Array::make(icon("reload")), "turntable", "", "Turntable (T)"));
    tb.push_back(div("grow"));
    tb.push_back(btn("tool", Array::make(icon("step-back"), span("", "Undo")), "undo", "", "Undo (Ctrl/Cmd+Z)"));
    tb.push_back(btn("tool", Array::make(icon("step-fwd"), span("", "Redo")), "redo", "", "Redo (Ctrl/Cmd+Shift+Z)"));
    tb.push_back(btn(d && d->dirty() ? "tool dirty" : "tool", Array::make(icon("save"), span("", "Save")), "save", "", "Save (Ctrl/Cmd+S)"));

    // ---- viewport chips (EdViewport's HUD)
    auto chip = [](const String &k, const String &v) { return div("chip", Array::make(span("b", k), span("", v))); };
    Array hud;
    if (!plan_.is_empty()) hud.push_back(chip("Plan", plan_));
    else hud.push_back(chip("Kit", kit_.is_empty() ? String::utf8("—") : kit_));
    if (plan_.is_empty()) hud.push_back(chip("Part", d && !d->selected.empty() ? gstr(d->selected) : String::utf8("—")));
    hud.push_back(chip("Grid", vformat("%s m", grid_)));
    if (view_pending_) hud.push_back(chip("Loading", String::utf8("building…")));   // the view waits for the workers
    if (!armed_id_.is_empty()) hud.push_back(chip("Place", armed_id_ + String::utf8(" — click the ground, Esc drops")));

    // ---- asset dock (senchara kitbash/kit_dock.lua): six tabs, a search, the active tab's tiles grouped by category
    Array dtabs;
    const char *dock_tabs[] = {"kits", "pieces", "materials", "primitives", "generators", "effects"};
    for (const char *t : dock_tabs) {
        Array kids = Array::make(span("", String(t).capitalize()));
        if (dock_tab_ == t) kids.push_back(bar("under"));
        dtabs.push_back(btn(dock_tab_ == t ? "dock-tab on" : "dock-tab", kids, "dock", t));
    }
    struct Tile { String group, label, key, kind, image, glyph; };
    std::vector<Tile> tiles;
    auto prefix = [](const std::string &id) { return gstr(id.substr(0, id.find(':'))); };
    if (dock_tab_ == "kits") {
        for (const String &k : kits_) {
            const auto &def = catalog_.kits[cstr(k)].def;
            const std::string cat = def.value("category", "");
            tiles.push_back({cat.empty() ? String("Other") : gstr(cat), k, k, "kit",
                             thumb_ready_.count(k) ? "thumbs:" + thumb_file(k).get_file() : String(), "cube"});
        }
    } else if (dock_tab_ == "pieces") {
        for (const auto &[id, e] : catalog_.pieces) {
            const std::string cat = e.def.value("category", "");
            tiles.push_back({cat.empty() ? String("Other") : gstr(cat), gstr(e.def.value("label", id)), gstr(id), "pieces", "", "layers"});
        }
    } else if (dock_tab_ == "materials") {
        for (const auto &[id, e] : catalog_.materials) {
            String image;   // its baked albedo, when the data dir has it
            const std::string albedo = e.def.value("outputs", json::object()).value("albedo", "");
            for (size_t i = 0; i < dirs_.size() && !albedo.empty(); ++i)
                if (e.file.rfind(dirs_[i] + "/", 0) == 0 && FileAccess::file_exists(gstr(dirs_[i] + "/" + albedo)))
                    image = "data" + String::num_int64(i) + ":" + gstr(albedo);
            tiles.push_back({prefix(id), gstr(id), gstr(id), "material", image, "paint"});
        }
    } else if (dock_tab_ == "primitives" || dock_tab_ == "generators") {
        const json &src = palette_.value(cstr(dock_tab_), json());
        auto add = [&](const std::string &id) { tiles.push_back({prefix(id), gstr(id), gstr(id), dock_tab_, "", dock_tab_ == "primitives" ? "cube" : "layers"}); };
        if (src.is_object()) for (auto it = src.begin(); it != src.end(); ++it) add(it.key());
        else if (src.is_array()) for (const json &id : src) add(id.get<std::string>());
    }
    const String df = dock_filter_.to_lower();
    std::vector<Tile> shown_tiles;
    for (const Tile &t : tiles)
        if (df.is_empty() || t.label.to_lower().contains(df) || t.key.to_lower().contains(df) || t.group.to_lower().contains(df))
            shown_tiles.push_back(t);
    std::stable_sort(shown_tiles.begin(), shown_tiles.end(), [](const Tile &a, const Tile &b) {
        if (a.group != b.group) {
            if ((a.group == "Other") != (b.group == "Other")) return b.group == "Other";
            return a.group < b.group;
        }
        return a.label < b.label;
    });
    Array dbody;
    if (dock_tab_ == "effects")
        dbody.push_back(div("empty", Array::make(span("", "Particle effects: the library does not host Particles "
                                                          "(docs/LESSONS.md), so there are none to place."))));
    else if (shown_tiles.empty()) dbody.push_back(div("empty", Array::make(span("", "Nothing matches."))));
    for (size_t i = 0; i < shown_tiles.size();) {
        const String group = shown_tiles[i].group;
        Array cards;
        for (; i < shown_tiles.size() && shown_tiles[i].group == group; ++i) {
            const Tile &t = shown_tiles[i];
            const bool on = (t.kind == "kit" && t.key == kit_) || (t.key == armed_id_ && t.kind == armed_kind_);
            Dictionary pic = t.image.is_empty() ? div("ph", Array::make(icon(t.glyph, "ic xl"))) : prop(el("img", "thumb"), "src", t.image);
            Dictionary card = btn(on ? "card on" : "card", Array::make(pic, span("name", t.label)), "tile", t.kind + String("|") + t.key, t.key);
            card["key"] = "tile:" + t.kind + "|" + t.key;
            cards.push_back(card);
        }
        dbody.push_back(span("dock-head", group));
        dbody.push_back(div("cards", cards));
    }
    Array dock;
    dock.push_back(div("dock-tabs", dtabs));
    dock.push_back(input("dock-search", dock_filter_, "dockfilter", "", true, String::utf8("Search assets…")));
    dock.push_back(div("dock-body", dbody));

    // ---- KITS tree (EdOutline): a folder per mod with its kit count, each kit with its part count, the shown kit
    // expanded to its parts (kind · material); then the plans
    Array tree;
    const String f = filter_.to_lower();
    std::map<String, std::vector<String>> mods;
    for (const String &k : kits_)
        if (f.is_empty() || k.to_lower().contains(f) || k == kit_) mods[mod_of(k)].push_back(k);
    auto row = [](const String &cls, int pad, const Array &kids, const String &ev, const String &arg) {
        return prop(btn("row " + cls, kids, ev, arg), "style", vformat("padding-left: %dpx", pad));
    };
    auto caret = [](bool open, bool any) { return any ? icon(open ? "chev-down" : "chev-right", "ic xs caret") : div("caret"); };
    for (const auto &[mod, list] : mods) {
        const bool open = !collapsed_.count("mod:" + mod);
        tree.push_back(row("", 10, Array::make(caret(open, true), icon("folder", "ic sm ico"), span("lbl", mod),
                                               span("meta", String::num_int64(list.size()))), "fold", "mod:" + mod));
        if (!open) continue;
        for (const String &k : list) {
            const bool is_kit = k == kit_, expanded = is_kit && d && !collapsed_.count("kit:" + k);
            auto di = docs_.find(k);
            const json &def = di != docs_.end() ? di->second.doc : catalog_.kits[cstr(k)].def;
            const json parts = def.value("parts", json::array());
            tree.push_back(row(is_kit ? "on" : "", 27, Array::make(caret(expanded, true), icon("cube", "ic sm ico"),
                                                                  span("lbl", k), span("meta", String::num_int64(parts.size()))), "kitrow", k));
            if (!expanded) continue;
            for (const json &p : parts) {
                const String pid = gstr(p.value("id", ""));
                const String meta = gstr(kind_of(p)) + String::utf8(" · ") + gstr(p.value("material", ""));
                tree.push_back(row(cstr(pid) == d->selected ? "on" : "", 62,
                                   Array::make(icon("layers", "ic sm ico"), span("lbl", pid), span("meta", meta)), "part", pid));
            }
        }
    }
    auto plan_folder = [&](const String &key, const String &name, const std::vector<std::string> &ids) {
        const bool open = expanded_.count(key) || std::find(ids.begin(), ids.end(), cstr(plan_)) != ids.end();
        tree.push_back(row("", 10, Array::make(caret(open, true), icon("folder", "ic sm ico"), span("lbl", name),
                                               span("meta", String::num_int64(ids.size()))), "fold", key));
        if (!open) return;
        for (const std::string &id : ids)
            tree.push_back(row(gstr(id) == plan_ ? "on" : "", 27, Array::make(div("caret"), icon("file", "ic sm ico"), span("lbl", gstr(id))),
                               "plan", gstr(id)));
    };
    std::vector<std::string> towns, layouts, rooms;
    for (const auto &t : plans_.towns) towns.push_back(t.id);
    for (const auto &l : plans_.layouts) layouts.push_back(l.id);
    for (const auto &r : plans_.rooms) rooms.push_back(r.id);
    plan_folder("plans:towns", "town plans", towns);
    plan_folder("plans:layouts", "town layouts", layouts);
    plan_folder("plans:rooms", "room plans", rooms);
    Array kits_panel;
    kits_panel.push_back(div("panel-hd", Array::make(span("ttl", "Kits"), div("grow"))));
    kits_panel.push_back(div("panel-tools", Array::make(div("search", Array::make(icon("filter"),
                                                                                  input("", filter_, "filter", "", true, "Filter"))))));
    kits_panel.push_back(div("tree", tree));

    // ---- INSPECTOR (EdInspector): the header (icon, id, type badge, file), then collapsible groups -- Kit, a selected
    // part's Part group or an instance's Template group, Outputs, Materials, Particles, Style
    Array groups;
    auto group = [&](const String &name, const String &meta, const Array &rows) {
        const bool open = !collapsed_.count("group:" + name);
        Array hd = Array::make(icon(open ? "chev-down" : "chev-right", "ic xs caret"), span("", name), div("grow"), span("group-meta", meta));
        Array g;
        g.push_back(btn("group-hd", hd, "fold", "group:" + name));
        if (open) g.push_back(div("group-body", rows));
        groups.push_back(div("group", g));
    };
    String head_icon = "ed-kitbash", head_title = String::utf8("—"), head_type = "KIT", head_file;
    if (!plan_.is_empty()) {
        head_icon = "file", head_title = plan_, head_type = "PLAN";
        group("Plan", "", Array::make(ref_row("id", plan_), div("note", Array::make(span("", "Plans are read-only here: edit the "
                                                                                          "plan JSON, then Hot-reload.")))));
    } else if (d) {
        const json &k = d->doc;
        head_title = gstr(d->id);
        const String file = gstr(d->file);   // <data dir>/kits/<file>: the whole path is in kb_state and on save
        const String short_file = file.get_base_dir().get_base_dir().get_file() + "/kits/" + file.get_file();
        head_file = short_file;
        const json parts = k.value("parts", json::array());
        Array kit_rows;
        kit_rows.push_back(ref_row("id", gstr(d->id)));
        kit_rows.push_back(ref_row("mod", mod_of(gstr(d->id))));
        kit_rows.push_back(ref_row("file", "kits/" + file.get_file()));
        kit_rows.push_back(ref_row("parts", String::num_int64(parts.size())));
        kit_rows.push_back(ref_row("triangles", String::num_int64(triangles_)));
        kit_rows.push_back(prop_row("Save into", Array::make(div("inp select", Array::make(span("v plain", "(owning mod)"), div("grow"),
                                                                                           icon("chev-down"))))));
        if (d->hand_formatted()) kit_rows.push_back(div("note", Array::make(span("", "Hand-formatted file: Save rewrites it in canonical form."))));
        group("Kit", "", kit_rows);
        Array out_rows;
        const json outputs = k.value("outputs", json::object());
        for (auto it = outputs.begin(); it != outputs.end(); ++it) out_rows.push_back(ref_row(gstr(it.key()), shown(*it)));
        if (outputs.empty()) out_rows.push_back(ref_row("outputs", "(template: none)"));
        group("Outputs", "", out_rows);
        std::set<std::string> mats;
        for (const json &p : parts) if (p.contains("material") && p["material"].is_string()) mats.insert(p["material"]);
        String used;
        for (const std::string &m : mats) used += (used.is_empty() ? "" : ", ") + gstr(m);
        group("Materials", String::num_int64(mats.size()), Array::make(ref_row("used", used.is_empty() ? String::utf8("—") : used)));
        const size_t np = k.value("particles", json::array()).size();
        group("Particles", String::num_int64(np), Array::make(ref_row("", np ? String("not shown: the library ignores particles")
                                                                             : String("no particles in this kit"))));
        Array styles;
        styles.push_back(btn(style_.is_empty() ? "seg-opt on" : "seg-opt", Array::make(span("", "default")), "style", ""));
        for (const String &s : styles_) styles.push_back(btn(s == style_ ? "seg-opt on" : "seg-opt", Array::make(span("", s)), "style", s));
        group("Style", style_.is_empty() ? String("default") : style_, Array::make(div("seg wide", styles)));
        const json *part = nullptr;
        for (const json &p : parts) if (p.value("id", "") == d->selected) part = &p;
        if (part) {
            Array pr;
            pr.push_back(ref_row("id", gstr(d->selected)));
            pr.push_back(ref_row("kind", gstr(kind_of(*part))));
            for (const char *t : {"at", "rot"}) {
                const json v = part->value(t, json::array({0, 0, 0}));
                Array comps;
                for (int i = 0; i < 3; ++i) comps.push_back(input("inp num", shown(v[i]), "field", String(t) + "." + String::num_int64(i)));
                pr.push_back(prop_row(t, Array::make(div("vec", comps))));
            }
            pr.push_back(prop_row("material", Array::make(input("inp", shown(part->value("material", json())), "field", "material"))));
            const json schema = edit_->part_schema(*part);
            const json params = part->value("params", json::object());
            for (auto it = schema.begin(); it != schema.end(); ++it) {
                const json v = params.contains(it.key()) ? params[it.key()] : it->value("default", json());
                pr.push_back(prop_row(gstr(it.key()), param_widgets(*it, v, "p." + gstr(it.key()))));
            }
            group("Part", gstr(kind_of(*part)), pr);
            groups.insert(1, groups.pop_back());   // right under Kit (senchara kit_providers.lua)
        } else if (k.contains("template")) {
            Array tr;
            tr.push_back(ref_row("template", shown(k["template"])));
            const json schema = edit_->template_schema(k);
            const json params = k.value("params", json::object());
            for (auto it = schema.begin(); it != schema.end(); ++it) {
                const json v = params.contains(it.key()) ? params[it.key()] : it->value("default", json());
                tr.push_back(prop_row(gstr(it.key()), param_widgets(*it, v, "tp." + gstr(it.key()))));
            }
            group("Template", "", tr);
            groups.insert(1, groups.pop_back());
        }
    }
    Array insp;
    insp.push_back(div("panel-hd", Array::make(span("ttl", "Inspector"), div("grow"), div("panel-tab", Array::make(span("", "Properties"))))));
    insp.push_back(div("insp-head", Array::make(icon(head_icon, "ic md amber"), span("insp-title", head_title),
                                               div("tag", Array::make(span("", head_type))), div("grow"), span("insp-id", head_file))));
    insp.push_back(div("insp-body", groups));

    // ---- status bar (EdStatus): kits and the shown document, the last message; the grid, selection, night, editors
    Array sb;
    sb.push_back(span("it", vformat("%d kits", kits_.size()) + String::utf8(" · ") + (current.is_empty() ? String::utf8("—") : current)));
    sb.push_back(span("it msg", status_));
    String right = vformat("grid %s m", grid_);
    if (d && d->dirty()) right += String(" | unsaved");
    if (mcp_on_) right += String(" | MCP");
    sb.push_back(span("it", right));
    sb.push_back(span("it dim", "night"));
    sb.push_back(prop(el("host", "night"), "name", "night"));
    sb.push_back(span("it", String::utf8("Editors · 1")));

    Array main;
    main.push_back(div("toolbar", tb));
    main.push_back(div("hole", Array::make(div("hud", hud))));
    main.push_back(div("split-row"));
    main.push_back(div("dock", dock));
    Array side;
    side.push_back(div("panel kits", kits_panel));
    side.push_back(div("split-row"));
    side.push_back(div("panel insp", insp));
    Array body;
    body.push_back(div("rail", rail));
    body.push_back(div("main", main));
    body.push_back(div("split-col"));
    body.push_back(div("side", side));
    Array root;
    root.push_back(div("top", top));
    root.push_back(div("body", body));
    root.push_back(div("status", sb));
    Dictionary tree_root = div("app", root);
    keys(tree_root, "app");
    ui_->submit_document(tree_root);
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
    } else if (ev == "dockfilter") {
        dock_filter_ = cmd.get("value", String());
        refresh_ui();
    } else if (ev == "search") {   // the header search: typing narrows the KITS tree; Enter opens the first match
        search_ = cmd.get("value", String());
        filter_ = search_;
        refresh_ui();
    } else if (ev == "searchgo") {
        const String q = String(cmd.get("value", search_)).strip_edges().to_lower();
        if (q.is_empty()) return;
        for (const String &k : kits_) if (k.to_lower().contains(q)) { show_kit(k); return; }
        for (const auto &p : plans_.towns) if (gstr(p.id).to_lower().contains(q)) { show_plan(gstr(p.id)); return; }
        for (const auto &p : plans_.layouts) if (gstr(p.id).to_lower().contains(q)) { show_plan(gstr(p.id)); return; }
        for (const auto &p : plans_.rooms) if (gstr(p.id).to_lower().contains(q)) { show_plan(gstr(p.id)); return; }
        status("nothing matches " + q), refresh_ui();
    } else if (ev == "kit" || ev == "tab") {
        if (catalog_.kits.count(cstr(arg))) show_kit(arg);
        else show_plan(arg);
    } else if (ev == "kitrow") {
        if (arg != kit_) collapsed_.erase("kit:" + arg), show_kit(arg);
        else {
            const String k = "kit:" + arg;
            if (collapsed_.count(k)) collapsed_.erase(k);
            else collapsed_.insert(k);
            refresh_ui();
        }
    } else if (ev == "fold") {   // a tree folder, the shown kit's parts, an inspector group
        if (arg.begins_with("plans:")) {
            if (expanded_.count(arg)) expanded_.erase(arg);
            else expanded_.insert(arg);
        } else if (collapsed_.count(arg)) collapsed_.erase(arg);
        else collapsed_.insert(arg);
        refresh_ui();
    } else if (ev == "tabclose") {
        auto it = std::find(tabs_.begin(), tabs_.end(), arg);
        if (it == tabs_.end()) return;
        const long i = it - tabs_.begin();
        tabs_.erase(it);   // an unsaved document keeps its edits (docs_); its kit reopens it
        const String current = plan_.is_empty() ? kit_ : plan_;
        if (arg == current && !tabs_.empty()) {
            const String next = tabs_[std::min<long>(i, (long)tabs_.size() - 1)];
            if (catalog_.kits.count(cstr(next))) show_kit(next);
            else show_plan(next);
        } else refresh_ui();
    } else if (ev == "tabscroll") {
        tab_first_ += arg.to_int();
        refresh_ui();
    } else if (ev == "plan") show_plan(arg);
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
    else if (ev == "tool") { tool_ = arg; refresh_ui(); }
    else if (ev == "grid") { grid_ = arg.to_float(); refresh_ui(); }
    else if (ev == "turntable") { turntable_ = !turntable_; refresh_ui(); }
    else if (ev == "rail") { if (arg != "Kitbash") status(arg + String(" is a Duskwind editor; the kit app has only Kitbash")), refresh_ui(); }
    else if (ev == "dock") { dock_tab_ = arg; refresh_ui(); }
    else if (ev == "tile") {   // Duskwind's kb_dock_tile: a kit opens; a piece / primitive / generator arms; a material paints
        const String kind = arg.get_slice("|", 0), id = arg.substr(kind.length() + 1);
        if (kind == "kit") show_kit(id);
        else if (kind == "material") {
            if (part_op("set_material", {{"material", cstr(id)}}).value("ok", false)) status("painted " + id);
        } else if (!doc() || !plan_.is_empty()) status("open a kit first"), refresh_ui();
        else if (armed_id_ == id && armed_kind_ == kind) armed_id_ = String(), status("disarmed"), refresh_ui();
        else armed_kind_ = kind, armed_id_ = id, status("click in the view to place " + id + " (Esc drops it)"), refresh_ui();
    } else if (ev == "field") on_field(arg, cmd.get("value", String()));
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
    }
}

} // namespace kitbash_app
