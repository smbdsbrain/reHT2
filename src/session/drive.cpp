#include <reht2/session/drive.hpp>
#include <reht2/sim/drive.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace reht2::session {

KeyPedals KeyPedals::for_load(const model::VehicleSpec& empty, std::uint32_t kg, Keyboard profile) noexcept {
    KeyPedals response;
    response.profile_=profile;
    // Interpolate between the empty and loaded ZIL tests (one third tare).
    // Only the measured keyboard profile gets this effective response.
    if (empty.slot==21 && empty.mass_kg>0)
        response.load_=static_cast<unsigned>(std::min(16.,48.*kg/empty.mass_kg)+.5);
    return response;
}

double KeyPedals::brake_pressure() const noexcept {
    const auto seconds=brake_/120.;
    const auto level=(seconds+.001)/(seconds+1.);
    return level>.1 ? level : 0.;
}

model::DriverInput KeyPedals::step(DriveKey key, double speed) noexcept {
    using model::Selector;
    // Fit to displacement during launch and braking. Units of gas_ are
    // 1/240 pedal travel. Switching Ctrl while holding Up keeps the ramp.
    const bool brake = key==DriveKey::down || (speed<0 && key!=DriveKey::release);
    if (brake || key==DriveKey::release) {
        throttle_ticks_ = gas_ = launch_ = 0;
        brake_ = brake ? std::min(brake_+1, profile_==Keyboard::freight ? 1000000u : 80u) : 0;
        // Use the time since throttle release at the start of this brake
        // application. A direct transition and a rolling stop have different
        // measured delays. Pressure then builds over the same interval.
        if (brake_==1) {
            const auto extra_ticks = 5+std::min(12u,recent_);
            delay_ = 14+(extra_ticks*load_+8)/16;
            if (profile_!=Keyboard::v1 && load_) {
                // Effective lag measured at key-down. Creep and first-gear
                // braking differ. Fade the correction out before cruising.
                const double v=std::abs(speed);
                const double ticks=std::clamp(21.-8*v,-4.,8.)*std::clamp(5.-v,0.,1.);
                delay_=static_cast<unsigned>(std::round(delay_+ticks*load_/16));
            }
        }
        if (recent_ && (!brake || profile_!=Keyboard::v1)) --recent_;
        const auto effort = brake_>delay_ ?
            std::min(820u+10*load_, (brake_-delay_)*(400+65*load_)/32) : 0u;
        return {speed==0 ? Selector::neutral : speed<0 ? Selector::reverse : Selector::drive,
                0, effort};
    }
    brake_ = 0;
    if (profile_==Keyboard::freight && throttle_ticks_<std::numeric_limits<std::uint32_t>::max())
        ++throttle_ticks_;
    if (speed==0 && launch_<24-(10*load_+8)/16) {
        ++launch_;
        return {};
    }
    recent_ = 14;
    const bool full = key==DriveKey::kickdown;
    if (profile_==Keyboard::freight) {
        // Both keys use elapsed time since release. Ctrl changes the
        // response curve without restarting it. 24/72 ticks are 0.2/0.6 s.
        const double t=throttle_ticks_;
        const auto level=full ? 1000.*t/(t+24.) : 850.*t/(t+72.);
        return {Selector::drive,static_cast<std::uint32_t>(level+.5),0};
    }
    gas_ = std::min(full ? 240u : 156u, gas_+(full ? 4u : 1u));
    // The loaded launch picks up faster past half pedal. Keep Ctrl+Up,
    // the empty truck and ordinary cruising above 8 m/s unchanged.
    unsigned effective = gas_;
    if (!full && load_ && gas_>122 && speed<8) {
        const auto extra = std::min(204u-gas_, (gas_-122)*5/2);
        effective += static_cast<unsigned>(extra*load_*std::min(1.,(8-speed)*.5)/16+.5);
    }
    return {Selector::drive, (effective*1000+120)/240, 0};
}

std::optional<std::uint64_t> FrameClock::advance(std::uint64_t elapsed_ns,
                                                  std::uint64_t budget) noexcept {
    if (!profile_.valid()) return std::nullopt;
    constexpr std::uint64_t second = 1000000000;
    // All supported profiles have numerator 1. Split first to avoid ns * rate overflow.
    const auto fraction = fraction_ + (elapsed_ns % second) * profile_.denominator;
    const auto whole = (elapsed_ns / second) * profile_.denominator + fraction / second;
    if (whole > std::numeric_limits<std::uint64_t>::max() - pending_) return std::nullopt;
    fraction_ = fraction % second;
    pending_ += whole;
    const auto steps = std::min(pending_, budget);
    pending_ -= steps;
    return steps;
}

model::VehicleSpec synthetic_vehicle() {
    model::VehicleSpec v{};
    v.name = "Synthetic";
    v.key = "synthetic-v1";
    v.mass_kg = 1000;
    v.wheel_radius_m = 0.5f;
    v.num_gear_raw = 4;
    v.air_drag_raw = 0.5f;
    v.max_torque_nm = 250;
    v.brake_power_raw = 6000;
    v.final_drive = 2;
    v.ratios = {-3, 0, 4, 2, 1};
    v.peak_rev_s = 30;
    return v;
}

DriveSession::DriveSession(DriveReplay plan, model::VehicleSpec vehicle, model::DriveState initial)
    : plan_(std::move(plan)), vehicle_(std::move(vehicle)), state_(initial), previous_(initial) {}

std::optional<DriveSession> DriveSession::create(DriveReplay plan, model::VehicleSpec vehicle) {
    if (plan.runs.empty() || plan.slot != vehicle.slot) return std::nullopt;
    if (plan.keyboard && plan.time.denominator!=120) return std::nullopt;
    if (plan.payload_kg>8000 || (plan.payload_kg && !plan.keyboard)) return std::nullopt;
    const auto response = KeyPedals::for_load(vehicle,plan.payload_kg,plan.response);
    vehicle.mass_kg+=static_cast<float>(plan.payload_kg);
    std::uint32_t remaining = DriveReplay::max_ticks;
    for (const auto& run : plan.runs) {
        if (!run.input.valid() || !run.ticks || run.ticks > remaining ||
            run.key>DriveKey::down) return std::nullopt;
        remaining -= run.ticks;
    }
    const auto initial = sim::initial_drive(vehicle, plan.time, plan.speed_mm_s);
    if (!initial) return std::nullopt;
    DriveSession run(std::move(plan), std::move(vehicle), *initial);
    run.pedals_ = response;
    return run;
}

bool DriveSession::advance() noexcept {
    if (done()) return false;
    const auto& run = plan_.runs[index_];
    const auto before = state_;
    const auto input = plan_.keyboard ? pedals_.step(run.key, state_.speed_m_s) : run.input;
    if (!sim::step_drive(vehicle_, plan_.time, input, state_)) return false;
    previous_ = before;
    last_input_ = input;
    if (++elapsed_ == run.ticks) {
        ++index_;
        elapsed_ = 0;
    }
    return true;
}

} // namespace reht2::session
