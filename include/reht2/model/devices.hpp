#pragma once

#include <array>
#include <cstdint>

namespace reht2::model {
// Bits are in the same order as the service panel, not the merchandise table.
enum class Part : unsigned {
    suspension,ventilation,engine_brake,frame,glass,lamps,engine,oil,snorkel,
    road_tyres,dirt_tyres,tank,abs,detector,paint,scanner,suppression,navigator,horn
};
constexpr std::uint32_t button(Part p) noexcept { return 1u<<static_cast<unsigned>(p); }
enum class Fire : std::uint32_t { clear,heating,burning,burnt,cooling };
enum class Horn : unsigned { silent,light,heavy,enhanced };
struct HornCue {
    Horn sound=Horn::silent;
    double radius=0,volume=0;
};
struct DevicePanel {
    std::uint32_t installed=0,lit=0;
    unsigned charges=0;
    Fire fire=Fire::clear;
    bool engine_warning=false,brake_warning=false,scanner=false;
    // Positions on the four independent 76-unit F3 service bars.
    std::array<unsigned,4> bars{}; // tyres, brakes, engine, cab
    std::array<unsigned,7> repair_cost{};
    HornCue horn{};
    unsigned detector=0; // 0 silent, 1..4 light sequence
    std::uint32_t engine_ppb=1000000000;
};
} // namespace reht2::model
