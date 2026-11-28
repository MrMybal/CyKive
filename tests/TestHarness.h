#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <string>

namespace cykive::test {

struct TestContext {
    int passed = 0;
    int failed = 0;

    void check(bool cond, const char* expr, const char* file, int line) {
        if (cond) {
            ++passed;
        } else {
            ++failed;
            std::cerr << "[FAIL] " << file << ":" << line << " -> " << expr << "\n";
        }
    }

    int summary(const char* suiteName) const {
        std::cout << "[" << suiteName << "] passed=" << passed << " failed=" << failed << "\n";
        return failed == 0 ? 0 : 1;
    }
};

} // namespace cykive::test

#define CYKIVE_CHECK(ctx, expr) (ctx).check(static_cast<bool>(expr), #expr, __FILE__, __LINE__)
#define CYKIVE_CHECK_EQ(ctx, a, b)                                                                 \
    do {                                                                                           \
        if (!((a) == (b))) {                                                                       \
            ++(ctx).failed;                                                                        \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " << #a                  \
                      << " == " << #b << "\n";                                                     \
        } else {                                                                                   \
            ++(ctx).passed;                                                                        \
        }                                                                                          \
    } while (0)
