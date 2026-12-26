#pragma once

#include <reht2/model/state.hpp>

namespace reht2::sim {

void step(model::State& state, model::Command command) noexcept;

} // namespace reht2::sim
