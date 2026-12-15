#pragma once
// A tiny shared test helper (no external framework): CHECK counts passes and failures.
#include <iostream>

static int failures = 0, checks = 0;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; std::cout << "  FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)

inline int testSummary() {
    std::cout << "\n" << (checks - failures) << " of " << checks << " checks passed.\n";
    return failures == 0 ? 0 : 1;
}
