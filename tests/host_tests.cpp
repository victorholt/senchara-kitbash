// host_tests.cpp -- the builder's Lua is embedded: a kit builds with no lua_dir from a working directory outside the
// repo; a lua_dir reads the builder from disk instead (an edit there takes effect, a missing dir is an error).
#include "core/mesh.hpp"
#include "tests/test_main.hpp"

#include <filesystem>
#include <fstream>

using namespace kitbash;
namespace fs = std::filesystem;

int main() {
    const std::string core = fs::absolute(std::string(KITBASH_DATA_DIR) + "/core").string();
    const fs::path tmp = fs::temp_directory_path() / "kitbash_host_tests";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    const fs::path cwd = fs::current_path();
    fs::current_path(tmp);   // nothing of the repo is reachable by a relative path from here

    auto embedded = build_kit({core}, "core:wood_wall");
    CHECK(embedded && embedded->triangles > 0, "builds with the embedded Lua outside the repo: " + embedded.error());

    auto from_src = build_kit({core}, "core:wood_wall", KITBASH_LUA_SRC);
    CHECK(from_src && embedded && from_src->triangles == embedded->triangles,
          "the lua_dir override (the source lua/) builds the same mesh: " + from_src.error());

    auto missing = Builder::open({core}, (tmp / "no_such_dir").string());
    CHECK(!missing && missing.error().find("kit_host") != std::string::npos,
          "a lua_dir without the builder is an error naming the file: " + missing.error());

    // a modder's edit on disk is what runs
    const fs::path mod_lua = tmp / "lua";
    fs::copy(KITBASH_LUA_SRC, mod_lua);
    std::ofstream(mod_lua / "kit_math.lua") << "error('edited on disk')\n";
    auto edited = Builder::open({core}, mod_lua.string());
    CHECK(!edited && edited.error().find("edited on disk") != std::string::npos,
          "the lua_dir's files are read, not the embedded ones: " + edited.error());

    fs::current_path(cwd);
    fs::remove_all(tmp);
    return kbtest::finish();
}
