#include <reht2/sim/fuel.hpp>
#include <reht2/model/station.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

namespace {
constexpr unsigned tank=1u<<11, oil=1u<<7, vents=1u<<1, represented=tank|oil|highway|vents;
}
std::uint32_t Equipment::buttons() const noexcept {
    return extras | (extra_tank ? tank : 0u) | (economy ? oil : 0u) |
           (ventilated_brakes ? vents : 0u) | (durable_tyres && !(extras&offroad) ? highway : 0u);
}
bool Equipment::valid() const noexcept {
    return !(extras&(~option_mask|represented)) && (!(extras&offroad) || durable_tyres);
}
std::optional<Equipment> Equipment::from_buttons(std::uint32_t bits) noexcept {
    if (bits>option_mask || (bits&tyre_pair)==tyre_pair) return {};
    return Equipment{bool(bits&tank),bool(bits&oil),bool(bits&tyre_pair),bool(bits&vents),bits&~represented};
}

std::optional<VehicleUse> VehicleUse::create(const VehicleSpec& v,double fraction,Equipment options) noexcept {
    if (!options.valid() || !(fraction>=0 && fraction<=1 && v.tank_l>0 && v.tank_l<=1e6 &&
          v.full_load_s>0 && v.full_load_s<=1e9 && v.peak_rev_s>0 && v.peak_rev_s<=1000 &&
          v.mass_kg>=1 && v.mass_kg<=1e6 && v.brake_power_raw>0 && v.brake_power_raw<=1e8)
        || v.trailer_type_raw) return {};
    VehicleUse result;
    result.slot_=v.slot;
    result.options_=options;
    result.capacity_=v.tank_l*(options.extra_tank ? 2. : 1.);
    result.full_load_s_=v.full_load_s*(options.extra_tank ? 2. : 1.);
    result.peak_rpm_=60.*v.peak_rev_s;
    result.decel_=static_cast<double>(v.brake_power_raw)/v.mass_kg;
    result.fuel_=fraction;
    return result;
}

std::optional<VehicleUse> VehicleUse::resume(const VehicleSpec& v,const Condition& saved) noexcept {
    if (v.slot!=saved.slot || !saved.valid()) return {};
    auto u=create(v,saved.fuel_ppb/1e9,saved.equipment);
    if (!u) return {};
    u->damage_ppb_=saved.damage_ppb;
    u->engine_=saved.engine_ppb/1e9;
    u->charges_used_=saved.charges_used;
    u->fire_=saved.fire;
    u->fire_ticks_=saved.fire_ticks;
    u->initial_mm_=saved.odometer_mm;
    u->tyres_=saved.tyres_ppb/1e9;
    u->brakes_=saved.brakes_ppb/1e9;
    u->heat_=saved.heat_ppb/1e9;
    return u;
}

Condition VehicleUse::condition() const noexcept {
    const auto ppb=[](double fraction) {
        return static_cast<std::uint32_t>(std::llround(fraction*1e9));
    };
    return {slot_,options_,ppb(fuel_),ppb(tyres_),ppb(brakes_),ppb(heat_),
            initial_mm_+static_cast<std::uint64_t>(std::llround(distance_*1000)),damage_ppb_,
            ppb(engine_),charges_used_,fire_,fire_ticks_};
}

std::optional<double> VehicleUse::tyres_after(double initial,double metres,bool durable) noexcept {
    if (!(initial>=0 && initial<=1 && metres>=0 && std::isfinite(metres))) return {};
    return std::max(0.,initial-metres/(durable ? 60000. : 30000.));
}

bool VehicleUse::step(const DriveState& drive,DriverInput input,double travel,
                      std::optional<double> pressure) noexcept {
    if (pressure && !(*pressure>=0 && *pressure<=1)) return false;
    const auto v=std::abs(drive.speed_m_s);
    const auto metres=std::abs(travel);
    if (!input.valid() || !(v<=1000 && metres<=100 && std::abs(drive.rpm)<=1e7)) return false;
    if ((distance_+metres)*1000>static_cast<double>(Condition::max_mm-initial_mm_)) return false;
    fire_tick();
    const auto pedal=std::max(.05,input.throttle*.001);
    const auto burn=burnt() ? 0. : std::min(fuel_,std::abs(drive.rpm)/peak_rpm_*pedal*(options_.economy ? .8 : 1.)
                                     /full_load_s_/hz);
    fuel_-=burn;
    consumed_+=burn*capacity_;
    distance_+=metres;
    tyres_=*tyres_after(tyres_,metres,options_.durable_tyres);
    // Keyboard deceleration already folds in a measured delay and gain.
    // Use pedal position for pad work instead. The grip cap here approximates
    // normal load across all wheels. Analogue replays supply aggregate force.
    const double scale=options_.ventilated_brakes ? 2. : 1.;
    const double floor=options_.ventilated_brakes ? .5 : .1;
    const auto effort=pressure ? *pressure*8.*(floor+(1.-floor)*brakes_)
                               : std::min(8.,input.brake*.001*decel_);
    if (effort>0) {
        const auto work=effort/10.*v/(v+5.)/hz;
        heat_=std::min(1.,heat_+work/(10*scale));
        brakes_=heat_>=1 ? 0 : std::max(0.,brakes_-work/(60*scale));
    } else heat_=std::max(0.,heat_-.5/(hz*scale));
    return true;
}

std::optional<Repair> VehicleUse::quote(Help service,double damage,double extra) const noexcept {
    if ((service!=Help::emergency && service!=Help::motorist) ||
        !(damage>=0 && damage<=1 && extra>=0 && extra<=1e9)) return {};
    const auto base=service==Help::emergency ? 1000. : 500.;
    const auto litres=capacity_*std::max(0.,.3-fuel_);
    // TECH holds a binary32 volume. Round once, at the ledger boundary.
    return Repair{std::llround((base+5000*damage+extra+2*litres)*1e6),litres};
}

bool VehicleUse::repair(Help service,std::int64_t available,double damage,double extra) noexcept {
    const auto offer=quote(service,damage,extra);
    return offer && repair(*offer,available);
}

bool VehicleUse::repair(const Repair& offer,std::int64_t available) noexcept {
    if (offer.price_micro<=0 || available<=offer.price_micro) return false;
    fuel_=std::max(.3,fuel_);
    tyres_=brakes_=1;
    heat_=0;
    damage_ppb_.fill(0);
    restore_engine();
    return true;
}

} // namespace reht2::sim
