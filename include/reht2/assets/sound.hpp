#pragma once

#include <reht2/model/road_sound.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {
[[nodiscard]] base::Result<model::RoadBank> load_road_sounds(const ports::IReadStore& source);
[[nodiscard]] base::Result<model::SoundBank> load_effects(const ports::IReadStore& source);
[[nodiscard]] base::Result<model::WeatherBank> load_weather_effects(const ports::IReadStore& source);
} // namespace reht2::assets
