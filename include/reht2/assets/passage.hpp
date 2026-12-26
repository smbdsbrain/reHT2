#pragma once

#include <reht2/model/trip.hpp>
#include <reht2/model/scene.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {

[[nodiscard]] base::Result<model::Zone> load_zone(const ports::IReadStore& source, unsigned side);
[[nodiscard]] base::Result<model::Scene> load_scenery(const ports::IReadStore& source, bool lite);

} // namespace reht2::assets
