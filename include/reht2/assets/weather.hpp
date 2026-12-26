#pragma once

#include <reht2/model/weather.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {
base::Result<model::Climate> load_climate(const ports::IReadStore&);
} // namespace reht2::assets
