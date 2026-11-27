// test_main.hpp -- the one tiny check helper every tests/<area>_tests.cpp uses.
// CHECK(cond, what) counts a case; finish() prints `RESULT: OK (N passed, M failed)` (or FAIL) and returns the exit
// code. A run that judged 0 cases is a failure: a test that silently checked nothing must not pass.
#pragma once
#include <cstdio>
#include <string>

namespace kbtest {
inline int passed = 0;
inline int failed = 0;

inline void check(bool ok, const std::string &what, const char *file, int line) {
    if (ok) { ++passed; return; }
    ++failed;
    std::printf("FAIL %s:%d: %s\n", file, line, what.c_str());
}

inline int finish() {
    const bool ok = failed == 0 && passed > 0;
    std::printf("RESULT: %s (%d passed, %d failed)\n", ok ? "OK" : "FAIL", passed, failed);
    return ok ? 0 : 1;
}
} // namespace kbtest

#define CHECK(cond, what) kbtest::check(static_cast<bool>(cond), what, __FILE__, __LINE__)
