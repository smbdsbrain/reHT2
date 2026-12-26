// Isolated arithmetic experiment. The only external unit linked is common/x87.cpp.
#include "x87.h"
#include <cstdint>
#include <cstdio>
#include <cstring>
#if defined(_M_IX86)
#include <float.h>
#endif

template<class T>
void bits(T x) {
    std::uint64_t n = 0;
    std::memcpy(&n, &x, sizeof x);
    std::printf("%llx ", static_cast<unsigned long long>(n));
}

int main() {
#if defined(_M_IX86)
    unsigned int control = 0;
    if (_controlfp_s(&control, _PC_53, _MCW_PC) || (control & _MCW_PC) != _PC_53)
        return 2;
#endif
    for (int k = -8192; k <= 8192; ++k) {
        double x = k / 1024.0;
        bits(x87_sin(x));
        bits(x87_cos(x));
        bits(x87_sqrt(1.0 + x * x));
        bits(x87_exp(x / 8.0));
        float vec[3] = {static_cast<float>(x), 1.0f, 0.125f};
        float result[3] = {};
        x87_normalize(vec, result);
        bits(result[0]);
        std::puts("");
    }
}
