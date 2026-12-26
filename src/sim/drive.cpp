#include <reht2/sim/drive.hpp>
#include <reht2/sim/wheels.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
namespace {

using model::VehicleSpec;
constexpr double tau = 6.2831853071795864769;
constexpr double rolling_m_s2 = 0.15;
constexpr double traction_limit_m_s2 = 8.0;
constexpr double idle_fraction = 0.4;
constexpr double upshift_fraction = 1.5;

bool supported(const VehicleSpec& v) noexcept {
    const auto in = [](double x, double lo, double hi) { return x >= lo && x <= hi; };
    if (v.trailer_type_raw || v.num_gear_raw < 2 || v.num_gear_raw >= v.ratios.size() ||
        !in(v.mass_kg, 1, 1e6) || !in(v.wheel_radius_m, 0.01, 10) ||
        !in(v.final_drive, 0.01, 100) || !in(v.max_torque_nm, 1, 1e6) ||
        !in(v.peak_rev_s, 1, 1000) || !in(v.brake_power_raw, 1, 1e8) ||
        !in(v.air_drag_raw, 0, 100) || !in(v.ratios[0], -100, -0.01) || v.ratios[1] != 0) {
        return false;
    }
    // Entries past the inclusive upper index are outside the active transmission.
    for (std::uint32_t i = 2; i <= v.num_gear_raw; ++i) {
        if (!in(v.ratios[i], 0.01, 100) || (i > 2 && v.ratios[i] >= v.ratios[i - 1])) return false;
    }
    return true;
}

double ratio(const VehicleSpec& v, std::uint32_t gear) noexcept {
    return std::abs(static_cast<double>(v.ratios[gear])) * v.final_drive;
}

double engine_rev_s(const VehicleSpec& v, std::uint32_t gear, double speed) noexcept {
    const double synchronous = std::abs(speed) * ratio(v, gear) / (tau * v.wheel_radius_m);
    return std::max(idle_fraction * v.peak_rev_s, synchronous);
}

std::uint32_t select_gear(const VehicleSpec& v, const model::DriveState& s,
                          model::Selector selector) noexcept {
    // An opposite direction request disengages the drive until a full stop.
    if (selector == model::Selector::neutral) return 1;
    if (selector == model::Selector::reverse) return s.speed_m_s > 0 ? 1u : 0u;
    if (s.speed_m_s < 0) return 1;

    auto gear = std::max<std::uint32_t>(2, s.gear);
    const auto peak_speed = [&](std::uint32_t g) {
        return tau * v.wheel_radius_m * v.peak_rev_s / ratio(v, g);
    };
    // Hysteresis for the same pair of gears, evaluated in the lower gear.
    while (gear < v.num_gear_raw && s.speed_m_s >= upshift_fraction * peak_speed(gear)) ++gear;
    while (gear > 2 && s.speed_m_s <= peak_speed(gear - 1)) --gear;
    return gear;
}

// Relative torque at a given fraction of peak engine speed. Use the
// same curve for choosing a gear and for accelerating in that gear.
double torque_fraction(double x) noexcept {
    x=std::max(.1,x);
    const auto square=(x-1)*(x-1);
    const auto bell=std::exp(-square*square);
    return x>=1 ? bell : bell*std::pow(x,.2)*std::sqrt(std::sin(tau*.25*x));
}

std::uint32_t automatic_gear(const VehicleSpec& v,const model::DriveState& s,
                             model::Selector selector) noexcept {
    if (selector!=model::Selector::drive || s.speed_m_s<0) return select_gear(v,s,selector);
    const auto wheel=s.speed_m_s/(tau*v.wheel_radius_m*v.peak_rev_s);
    const auto pull=[&](unsigned gear) {
        const auto reduction=ratio(v,gear);
        return reduction*torque_fraction(wheel*reduction);
    };
    // A small gain is not worth interrupting drive. With more widely
    // spaced ratios a shift can skip gears, including a downshift on a hill.
    unsigned best=std::max(2u,s.gear);
    auto required=1.2*pull(best);
    for (unsigned g=2;g<=v.num_gear_raw;++g) {
        const auto force=pull(g);
        if (force>required) {
            required=force;
            best=g;
        }
    }
    return best;
}

// A manual change opens the clutch for 150 ms. Count physical ticks,
// even if several render frames are skipped or the command is replayed.
struct Selection {
    unsigned gear=1,target=0,left=0,from=0;
    void finish(model::DriveState& s,bool off) const noexcept {
        s.target=target;
        s.shift_left=left;
        s.automatic_from=from;
        s.ignition_off=off;
        if (off) s.rpm=0;
    }
};
Selection choose(const VehicleSpec& v,const model::DriveState& s,model::TimeProfile time,
                 model::DriverInput key,bool loaded,bool timed=false) noexcept {
    if (key.ignition_off) return {};
    if (!key.manual || key.selector!=model::Selector::drive) {
        auto coupled=s;
        if (timed && s.automatic_from>=2 && s.automatic_from<=v.num_gear_raw)
            coupled.gear=s.automatic_from;
        // Once the clutch opens, apply the hysteresis band to the requested
        // ratio. A slight speed drop during the interruption must not make
        // the automatic repeatedly disengage and re-engage the same gear.
        auto proposed=coupled;
        if (timed && s.automatic_from && s.target>=2 && s.target<=v.num_gear_raw)
            proposed.gear=s.target;
        const auto candidate=loaded ? automatic_gear(v,proposed,key.selector) : select_gear(v,s,key.selector);
        if (!timed || coupled.gear<2 || candidate<2 || candidate==coupled.gear) return {candidate};
        // Open the clutch for the first interval exceeding 5 ms. Recheck
        // the force margin at engagement against the previous forward ratio.
        const unsigned delay=s.automatic_from && s.target==candidate ? s.shift_left : time.denominator/200+1;
        return delay ? Selection{1,candidate,delay-1,coupled.gear} : Selection{candidate};
    }
    if (s.speed_m_s<0 || key.manual==1) return {};
    if (key.manual==s.gear) return {key.manual};
    unsigned delay=!s.automatic_from && s.gear==1 && s.target==key.manual ? s.shift_left : time.denominator*3/20;
    return delay ? Selection{1,key.manual,delay-1} : Selection{key.manual};
}

bool integrate(const VehicleSpec& v,model::DriveState& s,std::uint32_t gear,
               double dt,double a,double sign) noexcept {
    const auto speed=std::abs(s.speed_m_s);
    if (!std::isfinite(a)) return false;

    // Integrate only the moving part of a stop tick. Dissipation cannot reverse motion.
    const double end = std::max(0.0, speed + a * dt);
    const double moving_dt = end == 0.0 && a < 0.0 ? speed / -a : dt;
    model::DriveState next;
    next.tick = s.tick + 1;
    next.gear = gear;
    next.speed_m_s = end == 0.0 ? 0.0 : sign * end;
    next.position_m = s.position_m + sign * (speed + end) * 0.5 * moving_dt;
    next.rpm = engine_rev_s(v, gear, end) * 60;
    if (!std::isfinite(next.speed_m_s) || !std::isfinite(next.position_m) ||
        !std::isfinite(next.rpm)) return false;
    if (gear != s.gear) next.events |= model::shifted;
    if (speed == 0 && end > 0) next.events |= model::started;
    if (speed > 0 && end == 0) next.events |= model::stopped;
    s = next;
    return true;
}

} // namespace

std::optional<model::DriveState> initial_drive(const model::VehicleSpec& vehicle,
                                              model::TimeProfile time,
                                              std::int32_t speed_mm_s) noexcept {
    if (!supported(vehicle) || !time.valid() || speed_mm_s < -100000 || speed_mm_s > 100000) {
        return std::nullopt;
    }
    model::DriveState state;
    state.speed_m_s = static_cast<double>(speed_mm_s) / 1000;
    state.rpm = engine_rev_s(vehicle, state.gear, state.speed_m_s) * 60;
    return state;
}

std::optional<model::DriveState> resume_drive(const VehicleSpec& v,std::uint32_t gear,double speed) noexcept {
    if (!supported(v) || gear>v.num_gear_raw || !(std::abs(speed)<=200.)) return {};
    model::DriveState state;
    state.gear=gear;
    state.speed_m_s=speed;
    // The distant driver has no gearbox simulation. A neutral seat at
    // cruising speed would show an impossible idle RPM on the first frame.
    if (gear==1 && speed>.05) state.gear=automatic_gear(v,state,model::Selector::drive);
    state.rpm=engine_rev_s(v,state.gear,speed)*60.;
    return state;
}

double tachometer(const VehicleSpec& v,const model::DriveState& drive,
                  model::DriverInput input) noexcept {
    if (input.ignition_off || !input.valid() || drive.gear>=v.ratios.size() || !(v.wheel_radius_m>0 && v.peak_rev_s>0))
        return 0;
    const auto peak=60.*v.peak_rev_s;
    const auto pedal=std::max(.05,input.throttle*.001);
    if (drive.gear==1) return 3.*pedal*peak;
    const auto coupled=60.*std::abs(drive.speed_m_s)*ratio(v,drive.gear)/(tau*v.wheel_radius_m);
    const auto grip=std::min(1.,coupled/(.5*peak));
    return std::max(.05*peak,grip*coupled+(1.-grip)*2.*pedal*peak);
}

bool step_drive(const VehicleSpec& v, model::TimeProfile time, model::DriverInput input,
                model::DriveState& s) noexcept {
    return step_on_road(v, time, input, 1, 0, s);
}

bool step_on_road(const VehicleSpec& v, model::TimeProfile time, model::DriverInput input,
                  double support, double gravity_along, model::DriveState& s) noexcept {
    if (!(support >= 0 && support <= 1 && std::abs(gravity_along) <= 10)) return false;
    if (!input.valid() || !time.valid() || !supported(v) || s.gear > v.num_gear_raw ||
        s.tick == std::numeric_limits<std::uint64_t>::max() || !std::isfinite(s.position_m) ||
        !std::isfinite(s.speed_m_s) || !std::isfinite(s.rpm) || s.rpm < 0) return false;

    if (input.manual>v.num_gear_raw) return false;
    const auto choice=choose(v,s,time,input,false);
    const auto gear=choice.gear;
    const double speed = std::abs(s.speed_m_s);
    const double dt = static_cast<double>(time.numerator) / time.denominator;
    const double rev_s = engine_rev_s(v, gear, speed);
    // Flat torque through the peak, then a linear taper to zero at twice the peak.
    const double fraction = std::clamp(2.0 - rev_s / v.peak_rev_s, 0.0, 1.0);
    const double pedal = input.brake ? 0.0 : input.throttle / 1000.0;
    const double pull = pedal * fraction * v.max_torque_nm * ratio(v, gear) / v.wheel_radius_m;
    const double brakes = input.brake / 1000.0 * v.brake_power_raw;
    const double drag = v.air_drag_raw * speed * speed;
    const double sign = s.speed_m_s < 0 || gear == 0 ? -1.0 : 1.0;
    const double contact = std::min(pull / v.mass_kg, traction_limit_m_s2)
                         - std::min(brakes / v.mass_kg, traction_limit_m_s2) - rolling_m_s2;
    const double a = support * (contact + sign * gravity_along) - drag / v.mass_kg;
    if (!integrate(v,s,gear,dt,a,sign)) return false;
    choice.finish(s,input.ignition_off);
    return true;
}

bool step_loaded(const VehicleSpec& v,model::TimeProfile time,model::DriverInput input,
                 RoadLoad load,model::DriveState& s,double support) noexcept {
    if (!(support>=0. && support<=1.)) return false;
    if (!input.valid() || !time.valid() || !supported(v) || s.gear>v.num_gear_raw ||
        !(load.engine>=0 && load.engine<=1 && std::abs(load.grade)<=10 && v.hub_span_m>=0 && v.hub_span_m<=200 &&
          v.roll_speed_factor_raw>=0 && v.roll_speed_factor_raw<=100 &&
          v.engine_brake_raw>=0 && v.engine_brake_raw<=1e6) ||
        s.tick==std::numeric_limits<std::uint64_t>::max() || !std::isfinite(s.position_m) ||
        !(std::abs(s.speed_m_s)<=1000 && s.rpm>=0 && std::isfinite(s.rpm))) return false;

    const auto u=std::abs(s.speed_m_s);
    if (input.manual>v.num_gear_raw) return false;
    const auto choice=choose(v,s,time,input,true,load.timed_automatic);
    const auto gear=choice.gear;
    auto coupled=s;
    coupled.gear=gear;
    auto* history=load.timed_automatic && load.running && time.denominator==120 ?
        &load.running->history() : nullptr;
    // The torque curve uses current shaft speed. Filtering its display
    // must not let a rapidly revving engine keep the previous peak torque.
    const auto raw_rev=tachometer(v,coupled,input)/60.;
    const auto rev=history && !input.ignition_off ? history->revs(raw_rev) : raw_rev;
    const auto ceiling=load.forced_engine ? 1.4 : 1.;
    const auto floor=load.forced_engine ? .25 : .15;
    const auto output=ceiling-(ceiling-floor)*(1.-load.engine);
    const auto full=v.max_torque_nm*torque_fraction(raw_rev/v.peak_rev_s)*output/(load.economy ? .8 : 1.);
    // The automatic driver exposes one analog brake axis. Neutral has
    // no coupling. The installed auxiliary brake adds up to twice k.
    const auto assist=load.engine_brake && gear!=1 ? 2.*std::sqrt(input.brake*.001) : 0.;
    const auto engine_brake=v.engine_brake_raw*raw_rev*(1.+assist);
    const auto gas=std::max(gear>2 ? .05 : 0.,input.brake ? 0. : input.throttle*.001);
    const auto torque=gas*full-(1.-gas)*engine_brake;
    const auto raw_thrust=torque*ratio(v,gear)/v.wheel_radius_m;
    const int direction=gear==1 ? 0 : gear ? 1 : -1;
    // Build pressure progressively. Close the throttle and brake without
    // retaining positive tractive effort from earlier samples.
    const auto thrust=history ? std::min(raw_thrust,history->pull(raw_thrust,direction)) : raw_thrust;
    const auto brake=input.brake*.001*v.brake_power_raw;

    // Project gravity onto the WAY tangent. Rolling losses come from
    // normal load on dry asphalt. The hub span sets the frontal drag scale.
    const auto sign=s.speed_m_s<0 || gear==0 ? -1. : 1.;
    const auto normal=10./std::hypot(1.,load.grade);
    const auto bearing=normal*(1.+std::min(1.,.033*u*v.roll_speed_factor_raw));
    auto rolling=.05*u/(20.+u)*(u+6.)/(u+3.)*bearing;
    const auto span=v.hub_span_m;
    const auto drag=v.air_drag_raw*(span>0 ? .6*span*span : 1.)*u*u;
    auto contact=std::clamp((thrust-brake)/v.mass_kg,-traction_limit_m_s2,traction_limit_m_s2);
    if (load.running) {
        if (!(load.brake_health>=0 && load.brake_health<=1)) return false;
        ContactRequest request;
        request.mass=v.mass_kg;
        request.speed=s.speed_m_s;
        request.normal=bearing;
        request.thrust=thrust;
        request.brake=brake*load.brake_health;
        request.assist=load.assist;
        request.tyres=load.tyres;
        request.wear_left=load.wear_left;
        if (!load.running->step(request,time)) return false;
        contact=load.running->frame().acceleration;
        rolling=load.running->frame().rolling;
    }
    // The speed-dependent vertical load projects on both axes of a slope.
    // The full tyre model already weights individual mounts by contact.
    // The coarse model only knows the supported fraction of the chassis.
    if (!load.running) { contact*=support; rolling*=support; }
    const auto accel=contact-rolling-drag/v.mass_kg-sign*bearing*load.grade*support;
    if (!integrate(v,s,gear,1./time.denominator,accel,sign)) return false;
    if (history) {
        if (input.ignition_off) *history={};
        else history->record(raw_rev,raw_thrust,direction);
        s.rpm=rev*60.;
    } else s.rpm=tachometer(v,s,input);
    choice.finish(s,input.ignition_off);
    return true;
}

} // namespace reht2::sim
