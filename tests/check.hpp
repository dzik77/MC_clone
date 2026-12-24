#pragma once
#include <iostream>

// A tiny test helper, so the project needs no test library. A failed CHECK prints where it
// happened and the test carries on; testResult() turns the count into the exit code for CTest.
inline int& failedChecks() {
    static int count = 0;
    return count;
}

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            failedChecks()++;                                                               \
            std::cerr << __FILE__ << ":" << __LINE__ << ": failed: " #condition << "\n";    \
        }                                                                                   \
    } while (false)

inline int testResult() {
    if (failedChecks() == 0) std::cout << "all checks passed" << std::endl;
    return failedChecks() == 0 ? 0 : 1;
}
