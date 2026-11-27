cmake_minimum_required(VERSION 3.20)
project(senchara_kitbash CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)   # the library links into Godot GDExtensions later

include(FetchContent)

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
if(UNIX AND NOT APPLE)
    target_compile_definitions(lua_static PRIVATE LUA_USE_LINUX)
elseif(APPLE)
    target_compile_definitions(lua_static PRIVATE LUA_USE_MACOSX)
endif()

# nlohmann/json (the release tarball carries a CMake project).
FetchContent_Declare(json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(json)

file(GLOB KITBASH_CORE_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/core/*.cpp)
add_library(kitbash_core STATIC ${KITBASH_CORE_SOURCES})
target_include_directories(kitbash_core PUBLIC ${CMAKE_SOURCE_DIR})
target_link_libraries(kitbash_core PUBLIC lua_static PRIVATE nlohmann_json::nlohmann_json)
# shortcut: the builder's Lua is read from the source tree at run time; embed it when a game ships the library.
target_compile_definitions(kitbash_core PRIVATE KITBASH_LUA_DIR="${CMAKE_SOURCE_DIR}/lua")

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
    target_compile_definitions(${name} PRIVATE KITBASH_DATA_DIR="${CMAKE_SOURCE_DIR}/data")
endforeach()
