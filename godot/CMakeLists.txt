# kitbash_godot -- the Godot runtime of the library: a GDExtension (KitLibrary, KitBuilder, KitLight, KitRuntimeCheck)
# linking kitbash_core. Added by the root CMakeLists when KITBASH_GODOT=ON (bin/build.sh godot). docs/runtime.md.
include(FetchContent)
# The bindings floor, not the editor version: a 4.5 extension loads in any newer 4.x editor. Do not bump to match it.
FetchContent_Declare(godot-cpp
    GIT_REPOSITORY https://github.com/godotengine/godot-cpp.git
    GIT_TAG godot-4.5-stable
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(godot-cpp)

file(GLOB KITBASH_GODOT_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(kitbash_godot SHARED ${KITBASH_GODOT_SOURCES})
target_link_libraries(kitbash_godot PRIVATE kitbash_core godot-cpp)
get_target_property(KITBASH_GODOT_SUFFIX godot-cpp GODOTCPP_SUFFIX)
# Built straight into the check project's bin/ (a res:// path cannot leave the project); a game copies it into its own.
set(KITBASH_GODOT_BIN ${CMAKE_CURRENT_SOURCE_DIR}/tests/check/bin)
set_target_properties(kitbash_godot PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    PREFIX "lib"
    OUTPUT_NAME "kitbash${KITBASH_GODOT_SUFFIX}"
    LIBRARY_OUTPUT_DIRECTORY "$<1:${KITBASH_GODOT_BIN}>"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${KITBASH_GODOT_BIN}>")
