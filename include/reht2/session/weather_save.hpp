#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/sim/weather.hpp>
#include <vector>

namespace reht2::session {
constexpr std::size_t weather_file_size=104;
std::vector<std::uint8_t> save_weather(const sim::Weather&,std::uint64_t edition);
std::optional<sim::Weather> read_weather(const model::Climate&,std::uint64_t edition,base::ByteView);
bool valid_weather_file(base::ByteView);
} // namespace reht2::session
