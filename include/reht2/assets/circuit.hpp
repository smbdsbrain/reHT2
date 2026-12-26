#pragma once

#include <reht2/model/circuit.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {
[[nodiscard]] base::Result<model::Circuit> circuit(const ports::IReadStore&,unsigned direction);
[[nodiscard]] base::Result<model::Circuit> network_circuit(const ports::IReadStore&,unsigned direction);
} // namespace reht2::assets
