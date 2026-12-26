#pragma once

#include <array>
#include <cstdint>

namespace reht2::model {
using Rgb=std::array<double,3>;
struct SkyColors {
    Rgb fog{},sun{},sky{},cloud{},ambient{},environment{},moon{};
};
struct SkyRange {
    double near_m=0,far_m=0,plane=1;
};
struct ClimateZone {
    // First axis clear / overcast. Colour keys run night, dawn, day, sunset.
    std::array<std::array<SkyColors,4>,2> color{};
    std::array<std::array<SkyRange,2>,2> range{};
    bool rain=true,sun=true,thunder=true;
};
struct WeatherSettings {
    unsigned start_seconds=36000,days=50,fair=60,period_ms=360000;
    unsigned zone=0; // 0 rotates the four outdoor palettes. 1..8 select a section.
};
struct Climate {
    std::array<ClimateZone,8> zones{};
    WeatherSettings settings{};
    std::uint64_t key=0;
};
enum class Beam : unsigned { off,low,high };
struct WeatherFrame {
    SkyColors color{};
    SkyRange fog{};
    std::uint64_t tick=0;
    unsigned day=0,second=0,zone=0;
    double elevation=0,overcast=0,rain=0,wet=0,reflection=0;
    double wind=0,cloud_scroll=0,glass=0,wiper=0;
    bool shelter=false,flash=false,thunder=false,swipe=false,wiping=false;
    bool night=false,traffic_lights=false;
    Beam lights=Beam::off;
};
} // namespace reht2::model
