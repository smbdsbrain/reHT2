#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace reht2::model {

struct Sample {
    std::uint32_t rate = 0;
    std::vector<std::int16_t> pcm;
};

enum Sound : unsigned { idle, gear, horn, crash, voice_count };
using SoundBank = std::array<Sample,voice_count>;
enum WeatherSound : unsigned { rainfall, gust, thunderclap, blade, weather_count };
struct WeatherBank { std::array<Sample,weather_count> clips{}; };

} // namespace reht2::model
