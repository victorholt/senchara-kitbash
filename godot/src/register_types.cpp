// register_types.cpp -- the extension's entry point (`kitbash_library_init`, named in the .gdextension file).
#include "kit_builder.hpp"
#include "kit_library.hpp"
#include "kit_runtime_check.hpp"

#include <gdextension_interface.h>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;

static void initialize(ModuleInitializationLevel level) {
    if (level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
    GDREGISTER_CLASS(kitbash_godot::KitLight);
    GDREGISTER_CLASS(kitbash_godot::KitLibrary);
    GDREGISTER_CLASS(kitbash_godot::KitBuilder);
    GDREGISTER_CLASS(kitbash_godot::KitRuntimeCheck);
}

static void uninitialize(ModuleInitializationLevel) {}

extern "C" GDExtensionBool GDE_EXPORT kitbash_library_init(GDExtensionInterfaceGetProcAddress get_proc_address,
                                                          GDExtensionClassLibraryPtr library,
                                                          GDExtensionInitialization *init) {
    GDExtensionBinding::InitObject init_obj(get_proc_address, library, init);
    init_obj.register_initializer(initialize);
    init_obj.register_terminator(uninitialize);
    init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
    return init_obj.init();
}
