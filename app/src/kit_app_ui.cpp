// kit_app_ui.cpp -- the LoomUI side panel: a document tree built in C++ on every change (Tapestry's hud.cpp idiom),
// styled by res://ui/app.css; its events come back through the surface's "command" signal.
#include "kit_app.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <godot_cpp/classes/canvas_layer.hpp>
#include <godot_cpp/classes/file_access.hpp>
#include <godot_cpp/variant/array.hpp>
#include <godot_cpp/variant/callable.hpp>

namespace kitbash_app {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }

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
Dictionary button(const String &cls, const String &text, const String &ev, const String &arg = String()) {
    Dictionary n = node("button", cls, text), pr, args, on;
    args["arg"] = arg;
    pr["event"] = ev;
    pr["args"] = args;
    on["press"] = pr;
    n["on"] = on;
    return n;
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
} // namespace

void KitApp::make_ui() {
    auto *layer = memnew(CanvasLayer);
    add_child(layer);
    ui_ = memnew(LoomWidgetSurface);
    ui_->set_name("Panel");
    ui_->set_panel("panel");
    ui_->set_mode("document");
    ui_->configure_document(FileAccess::get_file_as_string("res://ui/app.css"), Dictionary());
    Dictionary boot = div("panel");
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
    night_slider_->set_custom_minimum_size(Vector2(200, 20));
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
    Array kids;
    kids.push_back(txt("title", "Kit app"));

    kids.push_back(txt("head", "Data"));
    for (const std::string &d : dirs_) kids.push_back(txt("dir", gstr(d)));
    kids.push_back(button("btn", "Rebuild (re-read the data)", "rebuild"));

    kids.push_back(txt("head", "Style"));
    Array styles;
    styles.push_back(button(style_.is_empty() ? "chip on" : "chip", "default", "style", ""));
    for (const String &s : styles_) styles.push_back(button(s == style_ ? "chip on" : "chip", s, "style", s));
    kids.push_back(div("chips", styles));

    kids.push_back(txt("head", "Day / night"));
    Dictionary host = node("host", "night");
    Dictionary hp = host["props"];
    hp["name"] = "night";
    kids.push_back(host);

    kids.push_back(txt("head", "Kits"));
    Dictionary filter = node("input", "filter");
    Dictionary fp = filter["props"], on, ch;
    fp["value"] = filter_;
    fp["placeholder"] = "filter kits";
    ch["event"] = "filter";
    on["change"] = ch;
    filter["on"] = on;
    kids.push_back(filter);

    Array list;
    const String f = filter_.to_lower();
    for (const String &k : kits_)
        if (f.is_empty() || k.to_lower().contains(f)) list.push_back(button(k == kit_ ? "item on" : "item", k, "kit", k));
    list.push_back(txt("head", "Town plans"));
    for (const auto &t : plans_.towns) {
        const String id = gstr(t.id);
        list.push_back(button(id == plan_ ? "item on" : "item", id, "plan", id));
    }
    list.push_back(txt("head", "Room plans"));
    for (const auto &r : plans_.rooms) {
        const String id = gstr(r.id);
        list.push_back(button(id == plan_ ? "item on" : "item", id, "plan", id));
    }
    kids.push_back(div("list", list));
    kids.push_back(txt("status", status_));

    Dictionary tree = div("panel", kids);
    keys(tree, "panel");
    ui_->submit_document(tree);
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
    else if (ev == "style") {
        style_ = arg;
        if (!kit_.is_empty()) show_kit(kit_);
        else if (!plan_.is_empty()) show_plan(plan_);
        else refresh_ui();
    } else if (ev == "rebuild") {
        reload();
        if (!plan_.is_empty()) show_plan(plan_);
        else if (!kit_.is_empty()) show_kit(kit_);
        else refresh_ui();
    }
}

} // namespace kitbash_app
