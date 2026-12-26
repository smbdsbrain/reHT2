#pragma once

#include <reht2/model/sound.hpp>

namespace reht2::model {
// Ordered only within this program. Resource lookup is by label.
enum class Cue : unsigned {
    idle, power, car_idle, car_power, shift, start, stop, brake, skid, gravel,
    bump, strike, crash, land, explode, fire, horn, light, upgraded,
    pass, siren, rotor, pager, photo, detector, water,
    driver, police, mafia, rival, fill, repair, shot, bullet, count
};
constexpr unsigned index(Cue c) noexcept { return static_cast<unsigned>(c); }
using RoadBank=std::array<Sample,index(Cue::count)>;

struct AudioState {
    static constexpr unsigned max_tracks=32, output_rate=24000;
    std::array<unsigned,5> levels{90,75,60,55,60};
    unsigned index=0;
    std::uint32_t key=2166136261u;
    std::uint64_t phase=0;
    bool playing=false;
    bool valid() const noexcept {
        for (const auto level:levels) if (level>100) return false;
        return index<max_tracks && phase<262144ull*output_rate;
    }
};
} // namespace reht2::model
