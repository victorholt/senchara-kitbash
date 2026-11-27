// kit_builder.hpp -- the core builder (core/mesh.hpp) for Godot: build a kit id with a style into GLB files. Thin: one
// kitbash::Builder (one Lua state; main thread). docs/runtime.md.
#pragma once
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/packed_string_array.hpp>

#include <memory>

namespace kitbash { class Builder; }

namespace kitbash_godot {
using namespace godot;

class KitBuilder : public RefCounted {
    GDCLASS(KitBuilder, RefCounted)
public:
    KitBuilder();
    ~KitBuilder() override;
    /// Loads the catalog under `data_dirs` (later dirs override by id) and the builder; false + last_error() on failure.
    bool open(const PackedStringArray &data_dirs);
    PackedStringArray kit_ids() const;
    PackedStringArray style_ids() const;
    bool needs_style(const String &kit_id) const;
    /// Builds every output of `kit_id` into `<out_dir>/<output path>`: { variant: written path }. Empty + last_error()
    /// (also printerr'd) on failure.
    Dictionary build(const String &kit_id, const String &style_id, const String &out_dir);
    String last_error() const { return error_; }

protected:
    static void _bind_methods();

private:
    void fail(const String &why);
    std::unique_ptr<kitbash::Builder> builder_;
    String error_;
};

} // namespace kitbash_godot
