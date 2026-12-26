#pragma once

#include <cstdint>

namespace reht2::model {

struct Command {
    bool pressed;
};

struct State {
    std::uint64_t tick = 0;
    std::uint64_t held_ticks = 0;
    std::uint64_t presses = 0;
    std::uint32_t rng = 0;
    bool pressed = false;
};

} // namespace reht2::model
