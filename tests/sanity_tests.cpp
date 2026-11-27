// sanity_tests.cpp -- the toolchain links: Lua runs, Result carries a value or an error.
#include "core/result.hpp"
#include "tests/test_main.hpp"

extern "C" {
#include <lauxlib.h>
#include <lua.h>
#include <lualib.h>
}

int main() {
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    CHECK(luaL_dostring(L, "return math.type(1), 2 + 3") == LUA_OK, "lua runs a chunk");
    CHECK(std::string(lua_tostring(L, -2)) == "integer", "Lua 5.4 integers");
    CHECK(lua_tointeger(L, -1) == 5, "lua arithmetic");
    lua_close(L);

    auto good = kitbash::Result<int>::ok(7);
    auto bad = kitbash::Result<int>::fail("nope");
    CHECK(good && good.value() == 7, "Result holds a value");
    CHECK(!bad && bad.error() == "nope", "Result holds an error");
    CHECK(std::string(kitbash::version()).size() > 0, "version");
    return kbtest::finish();
}
