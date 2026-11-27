#include "kit_builder.hpp"

#include "core/glb_writer.hpp"
#include "core/mesh.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

namespace kitbash_godot {

namespace {
String gstr(const std::string &s) { return String::utf8(s.c_str()); }
std::string cstr(const String &s) { return s.utf8().get_data(); }
} // namespace

KitBuilder::KitBuilder() = default;
KitBuilder::~KitBuilder() = default;

void KitBuilder::fail(const String &why) {
    error_ = why;
    UtilityFunctions::printerr("KitBuilder: ", why);
}

bool KitBuilder::open(const PackedStringArray &data_dirs) {
    builder_.reset();
    error_ = String();
    std::vector<std::string> dirs;
    for (const String &d : data_dirs) dirs.push_back(cstr(d));
    auto b = kitbash::Builder::open(dirs);
    if (!b) {
        fail(gstr(b.error()));
        return false;
    }
    builder_ = std::make_unique<kitbash::Builder>(std::move(b.value()));
    return true;
}

PackedStringArray KitBuilder::kit_ids() const {
    PackedStringArray out;
    if (builder_) for (const auto &[id, e] : builder_->catalog().kits) out.append(gstr(id));
    return out;
}

PackedStringArray KitBuilder::style_ids() const {
    PackedStringArray out;
    if (builder_) for (const auto &[id, e] : builder_->catalog().styles) out.append(gstr(id));
    return out;
}

bool KitBuilder::needs_style(const String &kit_id) const { return builder_ && builder_->needs_style(cstr(kit_id)); }

Dictionary KitBuilder::build(const String &kit_id, const String &style_id, const String &out_dir) {
    Dictionary out;
    error_ = String();
    if (!builder_) {
        fail("build " + kit_id + ": open() the builder first");
        return out;
    }
    auto meshes = builder_->build(cstr(kit_id), cstr(style_id));
    if (!meshes) {
        fail(gstr(meshes.error()));
        return out;
    }
    for (const kitbash::MeshData &m : meshes.value()) {
        const std::string path = cstr(out_dir) + "/" + m.output_path;
        auto w = kitbash::write_glb_file(m, path, &builder_->catalog());
        if (!w) {
            fail(gstr(w.error()));
            return Dictionary();
        }
        out[gstr(m.variant)] = gstr(path);
    }
    return out;
}

void KitBuilder::_bind_methods() {
    ClassDB::bind_method(D_METHOD("open", "data_dirs"), &KitBuilder::open);
    ClassDB::bind_method(D_METHOD("kit_ids"), &KitBuilder::kit_ids);
    ClassDB::bind_method(D_METHOD("style_ids"), &KitBuilder::style_ids);
    ClassDB::bind_method(D_METHOD("needs_style", "kit_id"), &KitBuilder::needs_style);
    ClassDB::bind_method(D_METHOD("build", "kit_id", "style_id", "out_dir"), &KitBuilder::build);
    ClassDB::bind_method(D_METHOD("last_error"), &KitBuilder::last_error);
}

} // namespace kitbash_godot
