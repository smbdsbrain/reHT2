#pragma once

#include <cstdint>

namespace reht2::model {

// Part of the replay identity. The step is always an exact rational in seconds.
struct TimeProfile {
    std::uint32_t numerator = 1;
    std::uint32_t denominator = 120;

    constexpr bool valid() const noexcept {
        return numerator == 1 && (denominator == 60 || denominator == 120 || denominator == 240);
    }
};

enum class Selector : std::uint8_t { reverse, neutral, drive };

struct DriverInput {
    Selector selector = Selector::neutral;
    std::uint32_t throttle = 0; // thousandths of full travel
    std::uint32_t brake = 0;
    // Zero retains the automatic selector. A positive index locks a TECH gear.
    std::uint32_t manual = 0;
    bool ignition_off = false;

    constexpr bool valid() const noexcept {
        return selector <= Selector::drive && throttle <= 1000 && brake <= 1000 && manual < 15;
    }
};

enum DriveEvent : std::uint32_t { shifted = 1, started = 2, stopped = 4 };

struct DriveState {
    std::uint64_t tick = 0;
    std::uint32_t gear = 1; // 0 reverse, 1 neutral, 2..N forward
    std::uint32_t events = 0;
    double position_m = 0;
    double speed_m_s = 0;
    double rpm = 0;
    std::uint32_t target = 0, shift_left = 0;
    bool ignition_off = false;
    std::uint32_t automatic_from=0; // previous ratio while the automatic clutch is open
};

} // namespace reht2::model
