#pragma once
#include <array>
#include <cstdint>

namespace reht2::presentation {
struct Headlights {
    static constexpr unsigned side=128;
    std::array<std::uint8_t,side*side*4> pixels;
    std::array<float,2> tilt,range;
    std::array<float,3> tint;
};
const Headlights& headlights();
} // namespace reht2::presentation
