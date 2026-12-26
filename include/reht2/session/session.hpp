#pragma once

#include <reht2/model/state.hpp>
#include <reht2/ports/input.hpp>

namespace reht2::session {

class Session {
public:
    explicit Session(std::uint32_t seed) noexcept { state_.rng = seed; }

    [[nodiscard]] const model::State& state() const noexcept { return state_; }
    // End of input and invalid samples leave the state untouched.
    [[nodiscard]] ports::Sample advance(const ports::IInput& input) noexcept;

private:
    model::State state_{};
};

} // namespace reht2::session
