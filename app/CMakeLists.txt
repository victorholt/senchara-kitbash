# kitbash_app -- the standalone kit app (docs/app.md): ONE GDExtension holding the app node (KitApp), the runtime
# classes (godot/src, minus its own entry point and check) and LoomUI's Godot adapter (loom_godot). Added by the root
# CMakeLists when KITBASH_APP=ON (bin/build.sh app).
include(FetchContent)
# The bindings floor (see godot/CMakeLists.txt): do not bump to match the editor.
FetchContent_Declare(godot-cpp
    GIT_REPOSITORY https://github.com/godotengine/godot-cpp.git
    GIT_TAG godot-4.5-stable
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(godot-cpp)

set(LOOM_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LOOM_GODOT_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/loomui ${CMAKE_BINARY_DIR}/loomui EXCLUDE_FROM_ALL)
add_subdirectory(${CMAKE_SOURCE_DIR}/third_party/loomui/godot/addon ${CMAKE_BINARY_DIR}/loom_addon EXCLUDE_FROM_ALL)

file(GLOB KITBASH_APP_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp)
add_library(kitbash_app SHARED ${KITBASH_APP_SOURCES}
    ${CMAKE_SOURCE_DIR}/godot/src/kit_library.cpp
    ${CMAKE_SOURCE_DIR}/godot/src/kit_builder.cpp)
target_include_directories(kitbash_app PRIVATE ${CMAKE_SOURCE_DIR}/godot/src)
target_link_libraries(kitbash_app PRIVATE kitbash_core loom_godot)
get_target_property(KITBASH_APP_SUFFIX godot-cpp GODOTCPP_SUFFIX)
set_target_properties(kitbash_app PROPERTIES
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    PREFIX "lib"
    OUTPUT_NAME "kitbash_app${KITBASH_APP_SUFFIX}"
    LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_SOURCE_DIR}/bin>"
    RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_SOURCE_DIR}/bin>")
