// kit_runtime_check.hpp -- the headless check (godot/tests/check, bin/build.sh godot --test): on _ready it loads the
// library, builds and instantiates kits (windowed: also draws a > 128th layer for a few frames), prints `kit_runtime_check: RESULT: OK (N passed, M failed)` and quits.
#pragma once
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/ref.hpp>
#include <godot_cpp/classes/sub_viewport.hpp>

namespace kitbash_godot {
using namespace godot;
class KitLibrary;

class KitRuntimeCheck : public Node {
    GDCLASS(KitRuntimeCheck, Node)
public:
    void _ready() override;
    void _process(double delta) override;

protected:
    static void _bind_methods();

private:
    void run(const PackedStringArray &dirs, const String &out_dir);
    void many_layers(const String &out_dir);   // > 128 materials: load, the baked COLOR_0, and (windowed) a drawn pixel
    void async_models(const Ref<KitLibrary> &lib, const String &out_dir);   // the async model API vs the sync one
    void finish();
    SubViewport *view_ = nullptr;
    String glbs_;                 // --glbs: a dir of built kit GLBs for the async check (else the kits built in run())
    PackedStringArray built_;
    int frames_ = 0;
};

} // namespace kitbash_godot
