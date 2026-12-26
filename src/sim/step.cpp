#include <reht2/sim/step.hpp>

namespace reht2::sim {

void step(model::State& state, model::Command command) noexcept {
    if (command.pressed) {
        ++state.held_ticks;
        if (!state.pressed) {
            ++state.presses;
        }
    }
    state.pressed = command.pressed;
    // Synthetic replay sequence, one transition modulo 2^32 per accepted tick.
    state.rng = static_cast<std::uint32_t>(1664525ULL * state.rng + 1013904223ULL);
    ++state.tick;
}

} // namespace reht2::sim
