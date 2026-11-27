// kit_runtime_check.hpp -- the headless check (godot/tests/check, bin/build.sh godot --test): on _ready it loads the
// library, builds and instantiates kits, prints `kit_runtime_check: RESULT: OK (N passed, M failed)` and quits.
#pragma once
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node.hpp>

namespace kitbash_godot {
using namespace godot;

class KitRuntimeCheck : public Node {
    GDCLASS(KitRuntimeCheck, Node)
public:
    void _ready() override;

protected:
    static void _bind_methods();

private:
    void run(const PackedStringArray &dirs, const String &out_dir);
};

} // namespace kitbash_godot
