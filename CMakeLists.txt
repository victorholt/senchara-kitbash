cmake_minimum_required(VERSION 3.20)
project(senchara_kitbash CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)   # the library links into Godot GDExtensions later

include(FetchContent)
option(KITBASH_GODOT "Build the Godot GDExtension runtime (godot/, target kitbash_godot)" OFF)
option(KITBASH_APP "Build the kit app (app/, target kitbash_app; needs third_party/loomui)" OFF)

# Lua 5.4, built from the lua.org sources as a static library (the tarball has no CMake of its own).
FetchContent_Declare(lua
    URL https://www.lua.org/ftp/lua-5.4.7.tar.gz
    URL_HASH SHA256=9fbf5e28ef86c69858f6d3d34eccc32e911c1a28b4120ff3e84aaa70cfbf1e30
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(lua)
file(GLOB LUA_SOURCES ${lua_SOURCE_DIR}/src/*.c)
list(REMOVE_ITEM LUA_SOURCES ${lua_SOURCE_DIR}/src/lua.c ${lua_SOURCE_DIR}/src/luac.c)
add_library(lua_static STATIC ${LUA_SOURCES})
target_include_directories(lua_static PUBLIC ${lua_SOURCE_DIR}/src)
# Both games embed their own Lua: keep ours out of a shared library's exported symbols (docs/LESSONS.md).
set_target_properties(lua_static PROPERTIES C_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(UNIX AND NOT APPLE)
    target_compile_definitions(lua_static PRIVATE LUA_USE_LINUX)
elseif(APPLE)
    target_compile_definitions(lua_static PRIVATE LUA_USE_MACOSX)
endif()

# nlohmann/json (the release tarball carries a CMake project).
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(json)

# The builder's Lua, embedded as byte arrays (regenerated when a lua/*.lua changes).
file(GLOB KITBASH_LUA_FILES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/lua/*.lua)
set(KITBASH_LUA_CPP ${CMAKE_BINARY_DIR}/generated/kitbash_lua.cpp)
add_custom_command(OUTPUT ${KITBASH_LUA_CPP}
    COMMAND ${CMAKE_COMMAND} "-DOUT=${KITBASH_LUA_CPP}" "-DDIR=${CMAKE_SOURCE_DIR}/lua"
            -P ${CMAKE_SOURCE_DIR}/cmake/embed_lua.cmake
    DEPENDS ${KITBASH_LUA_FILES} ${CMAKE_SOURCE_DIR}/cmake/embed_lua.cmake
    COMMENT "Embedding lua/*.lua")

file(GLOB KITBASH_CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/core/*.cpp)
add_library(kitbash_core STATIC ${KITBASH_CORE_SOURCES} ${KITBASH_LUA_CPP})
target_include_directories(kitbash_core PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(kitbash_core PUBLIC lua_static nlohmann_json::nlohmann_json)
set_target_properties(kitbash_core PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
# grow_town gives the same bits on every platform: no fused multiply-add contraction there (MSVC's /fp:precise does
# not contract). A game compiling core/*.cpp in its own target must pass the same flag (docs/plans.md).
if(NOT MSVC)
    set_source_files_properties(${CMAKE_SOURCE_DIR}/core/town_layout.cpp ${CMAKE_SOURCE_DIR}/core/bake.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()

if(EXISTS ${CMAKE_SOURCE_DIR}/cli/kitbash_cli.cpp)
    add_executable(kitbash ${CMAKE_SOURCE_DIR}/cli/kitbash_cli.cpp)
    target_link_libraries(kitbash PRIVATE kitbash_core)
endif()

# One test executable per tests/<area>_tests.cpp.
file(GLOB KITBASH_TESTS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/tests/*_tests.cpp)
foreach(src ${KITBASH_TESTS})
    get_filename_component(name ${src} NAME_WE)
    add_executable(${name} ${src})
    target_link_libraries(${name} PRIVATE kitbash_core nlohmann_json::nlohmann_json)
    target_compile_definitions(${name} PRIVATE KITBASH_DATA_DIR="${CMAKE_SOURCE_DIR}/data"
                                               KITBASH_LUA_SRC="${CMAKE_SOURCE_DIR}/lua")
endforeach()

if(KITBASH_GODOT)
    add_subdirectory(${CMAKE_SOURCE_DIR}/godot)
endif()

if(KITBASH_APP)
    add_subdirectory(${CMAKE_SOURCE_DIR}/app)
endif()
