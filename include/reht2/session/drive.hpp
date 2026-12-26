#pragma once

#include <reht2/model/drive.hpp>
#include <reht2/model/vehicle.hpp>

#include <cstddef>
#include <array>
#include <optional>
#include <string_view>
#include <variant>
#include <vector>

namespace reht2::session {

// Accumulate ns * ticks/s. Calls with a zero duration drain existing debt.
class FrameClock {
public:
    explicit FrameClock(model::TimeProfile profile) noexcept : profile_(profile) {}
    [[nodiscard]] std::optional<std::uint64_t> advance(std::uint64_t elapsed_ns,
                                                       std::uint64_t budget) noexcept;
    [[nodiscard]] std::uint64_t pending() const noexcept { return pending_; }
    [[nodiscard]] double interpolation() const noexcept { return static_cast<double>(fraction_)/1e9; }

private:
    model::TimeProfile profile_;
    std::uint64_t fraction_ = 0;
    std::uint64_t pending_ = 0;
};

// Both the cab and the route driver latch B independently of the
// service pedal. Keep the requested gear when overriding the pedals.
inline void hold_parking_brake(model::DriverInput& request) noexcept {
    request.throttle=0;
    request.brake=1000;
}

enum class DriveKey { release, up, kickdown, down };
enum class Keyboard { v1, v2, freight };

// 120 Hz keyboard response. The analogue replay profile bypasses this filter.
class KeyPedals {
public:
    static KeyPedals for_load(const model::VehicleSpec& empty, std::uint32_t kg,
                              Keyboard profile=Keyboard::v1) noexcept;
    void change_load(const model::VehicleSpec& empty,std::uint32_t kg) noexcept {
        load_=for_load(empty,kg,profile_).load_;
    }
    [[nodiscard]] model::DriverInput step(DriveKey key, double speed) noexcept;
    // Normalized pedal travel for pad work, independent of the measured stopping lag.
    [[nodiscard]] double brake_pressure() const noexcept;
private:
    friend struct HeldControls;
    unsigned load_ = 0;
    std::uint32_t throttle_ticks_ = 0;
    unsigned gas_ = 0, launch_ = 0, brake_ = 0, recent_ = 0;
    unsigned delay_ = 0;
    Keyboard profile_ = Keyboard::v1;
};

struct Keys;
class Shifter;
// Physical scripts use logical (already remapped) keys. A journal resumes
// between two samples, including the pedal ramp and shifter edge latch.
struct HeldControls {
    unsigned mask=0,gear=1,service=0;
    bool off=false;
    KeyPedals pedals{};
    bool active() const noexcept;
    static HeldControls capture(const Keys&,const KeyPedals&,const Shifter&) noexcept;
    void apply(Keys&,KeyPedals&,Shifter&) const noexcept;
    using Words=std::array<std::uint32_t,6>;
    Words encode() const noexcept;
    static std::optional<HeldControls> decode(Words,unsigned ticks) noexcept;
};

struct ControlRun {
    std::uint32_t ticks;
    model::DriverInput input;
    DriveKey key = DriveKey::release;
};

struct DriveReplay {
    static constexpr std::size_t max_bytes = 65536;
    static constexpr std::uint32_t max_ticks = 1000000;

    model::TimeProfile time;
    bool synthetic = true;
    std::uint64_t tech_key = 0;
    std::uint32_t slot = 0;
    std::int32_t speed_mm_s = 0;
    std::vector<ControlRun> runs;
    bool keyboard = false;
    std::uint32_t payload_kg = 0;
    Keyboard response = Keyboard::v1;
};

struct ReplayError {
    std::size_t line;
    const char* reason;
};

[[nodiscard]] std::variant<DriveReplay, ReplayError> parse_drive(std::string_view text);
[[nodiscard]] model::VehicleSpec synthetic_vehicle();

// Own the plan and the immutable description, never an address in an asset catalog.
class DriveSession {
public:
    [[nodiscard]] static std::optional<DriveSession> create(DriveReplay plan,
                                                           model::VehicleSpec vehicle);
    [[nodiscard]] bool done() const noexcept { return index_ == plan_.runs.size(); }
    [[nodiscard]] const model::DriveState& state() const noexcept { return state_; }
    [[nodiscard]] const model::DriveState& previous() const noexcept { return previous_; }
    [[nodiscard]] model::DriverInput last_input() const noexcept { return last_input_; }
    [[nodiscard]] bool advance() noexcept;

private:
    DriveSession(DriveReplay plan, model::VehicleSpec vehicle, model::DriveState initial);

    DriveReplay plan_;
    model::VehicleSpec vehicle_;
    std::size_t index_ = 0;
    std::uint32_t elapsed_ = 0;
    model::DriveState state_;
    model::DriveState previous_;
    model::DriverInput last_input_{};
    KeyPedals pedals_{};
};

} // namespace reht2::session
