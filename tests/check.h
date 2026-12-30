#pragma once

#include <cstdio>
#include <exception>

// A deliberately tiny test harness: no dependency to download or learn.
// Unlike assert(), CHECK also runs in release builds and does not stop the test.
namespace check {

inline int failures = 0;

inline int finish() {
    if (failures == 0) {
        std::puts("all checks passed");
    }
    return failures == 0 ? 0 : 1;
}

}  // namespace check

#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition); \
            ++check::failures;                                                  \
        }                                                                       \
    } while (false)

#define CHECK_THROWS(expression, type)                                                      \
    do {                                                                                    \
        bool caught = false;                                                                \
        try {                                                                               \
            (void)(expression);                                                             \
        } catch (const type&) {                                                             \
            caught = true;                                                                  \
        }                                                                                   \
        if (!caught) {                                                                      \
            std::printf("%s:%d: did not throw: %s\n", __FILE__, __LINE__, #expression);     \
            ++check::failures;                                                              \
        }                                                                                   \
    } while (false)
