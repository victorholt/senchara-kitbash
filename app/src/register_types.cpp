// register_types.cpp -- the kit app's extension entry point (`kit_app_library_init`, named in app/kit_app.gdextension).
// One extension: the runtime classes (godot/src) and LoomUI's surface are registered here, next to the app's node, so
// KitApp calls KitLibrary/KitBuilder as C++ (docs/app.md).
#include "kit_app.hpp"
#include "kit_builder.hpp"
#include "kit_library.hpp"

#include "loom_godot/loom_widget_surface.hpp"

#include <gdextension_interface.h>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/godot.hpp>

using namespace godot;

static void initialize(ModuleInitializationLevel level) {
    if (level != MODULE_INITIALIZATION_LEVEL_SCENE) return;
    GDREGISTER_CLASS(kitbash_godot::KitLight);
    GDREGISTER_CLASS(kitbash_godot::KitLibrary);
    GDREGISTER_CLASS(kitbash_godot::KitBuilder);
    GDREGISTER_CLASS(LoomWidgetSurface);
    GDREGISTER_CLASS(kitbash_app::KitApp);
}

static void uninitialize(ModuleInitializationLevel) {}

extern "C" GDExtensionBool GDE_EXPORT kit_app_library_init(GDExtensionInterfaceGetProcAddress get_proc_address,
                                                          GDExtensionClassLibraryPtr library,
                                                          GDExtensionInitialization *init) {
    GDExtensionBinding::InitObject init_obj(get_proc_address, library, init);
    init_obj.register_initializer(initialize);
    init_obj.register_terminator(uninitialize);
    init_obj.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
    return init_obj.init();
}
