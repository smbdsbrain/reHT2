#pragma once

#include <cstdio>
#include <cstdlib>

// Keep checks active in optimized builds.
#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); \
        std::exit(EXIT_FAILURE); \
    } \
} while (false)
