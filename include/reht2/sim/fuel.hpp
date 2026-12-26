#pragma once

#include <reht2/model/delivery.hpp>
#include <reht2/model/devices.hpp>
#include <reht2/sim/drive.hpp>
#include <optional>

namespace reht2::sim {

struct Equipment {
    bool extra_tank=false, economy=false, durable_tyres=false, ventilated_brakes=false;
    // The four original flags retain their binary representation in RHTC.
    // Other options use panel order, with bit 10 distinguishing off-road tyres.
    std::uint32_t extras=0;
    std::uint32_t buttons() const noexcept;
    bool has(model::Part option) const noexcept { return (buttons()&model::button(option))!=0; }
    bool navigator() const noexcept { return has(model::Part::navigator); }
    double body_impulse(double dv) const noexcept { return has(model::Part::frame) ? .3*dv : dv; }
    double cargo_impulse(double dv) const noexcept {
        const auto impulse=body_impulse(dv);
        return has(model::Part::suspension) ? .3*impulse : impulse;
    }
    double cab_damage(double dv) const noexcept;
    double glass_factor() const noexcept { return has(model::Part::glass) ? .2 : 1.; }
    model::HornCue horn(double mass,bool held,bool external,bool disabled=false) const noexcept;
    unsigned signal(double distance_fraction) const noexcept;
    RoadLoad load(double grade) const noexcept {
        RoadLoad effort{grade,economy,bool(extras&(1u<<6)),bool(extras&(1u<<2))};
        effort.air_suspension=has(model::Part::suspension);
        return effort;
    }
    static std::optional<Equipment> from_buttons(std::uint32_t) noexcept;
    bool valid() const noexcept;
    std::uint32_t flags() const noexcept {
        return (extra_tank ? 1u : 0u) | (economy ? 2u : 0u) | (durable_tyres ? 4u : 0u) |
               (ventilated_brakes ? 8u : 0u);
    }
};

// Integer settlement boundary. No layout or floating-point representation
// of a C++ object is part of the company save format.
struct Condition {
    static constexpr std::uint32_t full=1000000000;
    static constexpr std::uint64_t max_mm=1000000000000000ull;
    std::uint32_t slot=0;
    Equipment equipment;
    std::uint32_t fuel_ppb=full, tyres_ppb=full, brakes_ppb=full, heat_ppb=0;
    std::uint64_t odometer_mm=0;
    std::array<std::uint32_t,5> damage_ppb{};
    std::uint32_t engine_ppb=full, charges_used=0;
    model::Fire fire=model::Fire::clear;
    std::uint32_t fire_ticks=0;
    bool has_damage_state() const noexcept {
        return engine_ppb!=full || charges_used || fire!=model::Fire::clear;
    }
    bool extended() const noexcept {
        if (has_damage_state()) return true;
        if (equipment.extras) return true;
        for (auto v:damage_ppb) if (v) return true;
        return false;
    }
    bool valid() const noexcept {
        if (engine_ppb>full || charges_used>3 ||
            (charges_used && !equipment.has(model::Part::suppression))) return false;
        switch (fire) {
        case model::Fire::clear: case model::Fire::burnt:
            if (fire_ticks) return false;
            break;
        case model::Fire::heating: case model::Fire::burning:
            if (fire_ticks>60*model::hz) return false;
            break;
        case model::Fire::cooling:
            if (fire_ticks>5*model::hz) return false;
            break;
        default: return false;
        }
        for (auto v:damage_ppb) if (v>full) return false;
        return equipment.valid() && fuel_ppb<=full && tyres_ppb<=full && brakes_ppb<=full && heat_ppb<=full &&
               odometer_mm<=max_mm;
    }
    bool operator==(const Condition& rhs) const noexcept {
        return slot==rhs.slot && equipment.flags()==rhs.equipment.flags() &&
               engine_ppb==rhs.engine_ppb && charges_used==rhs.charges_used &&
               fire==rhs.fire && fire_ticks==rhs.fire_ticks &&
               equipment.extras==rhs.equipment.extras && damage_ppb==rhs.damage_ppb &&
               fuel_ppb==rhs.fuel_ppb && tyres_ppb==rhs.tyres_ppb && brakes_ppb==rhs.brakes_ppb &&
               heat_ppb==rhs.heat_ppb && odometer_mm==rhs.odometer_mm;
    }
};

enum class Help { emergency, motorist };
struct Repair {
    std::int64_t price_micro;
    double litres;
};

class VehicleUse {
public:
    static std::optional<VehicleUse> create(const model::VehicleSpec& vehicle,
                                           double fraction=1,Equipment options={}) noexcept;
    static std::optional<VehicleUse> resume(const model::VehicleSpec&,const Condition&) noexcept;
    Condition condition() const noexcept;
    // The drivetrain provides the final speed and engine speed for one 120 Hz tick.
    bool step(const model::DriveState&,model::DriverInput,double signed_travel_m,
              std::optional<double> brake_pressure={}) noexcept;
    static std::optional<double> tyres_after(double initial,double metres,bool durable=false) noexcept;
    std::optional<Repair> quote(Help service,double truck_damage=0,double extra=0) const noexcept;
    // A confirmed CB repair uses the quoted amount even if fuel was
    // consumed before the driver confirmed the work.
    bool repair(const Repair& offer,std::int64_t available_micro) noexcept;
    bool repair(Help service,std::int64_t available_micro,double truck_damage=0,double extra=0) noexcept;
    double capacity() const noexcept { return capacity_; }
    double fuel() const noexcept { return fuel_; }
    double used_l() const noexcept { return consumed_; }
    double distance_m() const noexcept { return static_cast<double>(initial_mm_)/1000.+distance_; }
    double trip_m() const noexcept { return distance_; }
    double tyres() const noexcept { return tyres_; }
    double brakes() const noexcept { return brakes_; }
    double heat() const noexcept { return heat_; }
    const auto& equipment() const noexcept { return options_; }
    bool empty() const noexcept { return fuel_<=0; }
    bool burnt() const noexcept { return fire_==model::Fire::burnt; }
    double engine() const noexcept { return burnt() ? 0. : engine_; }
    RoadLoad load(double grade) const noexcept {
        auto effort=options_.load(grade);
        effort.engine=engine();
        effort.tyres=options_.has(model::Part::dirt_tyres) ? model::Tyre::dirt :
                     options_.durable_tyres ? model::Tyre::road : model::Tyre::standard;
        effort.wear_left=tyres_;
        const auto floor=options_.ventilated_brakes ? .5 : .1;
        effort.brake_health=floor+(1.-floor)*brakes_;
        effort.assist=options_.has(model::Part::abs);
        return effort;
    }
    unsigned charges() const noexcept {
        return options_.has(model::Part::suppression) ? 4-charges_used_ : 0;
    }
    auto fire() const noexcept { return fire_; }
    bool burning() const noexcept { return fire_==model::Fire::heating || fire_==model::Fire::burning; }
    bool ignite(bool flash=true) noexcept;
    bool near_fire(double distance_squared) noexcept;
    bool extinguish(bool consume=true) noexcept;
    bool shot(double power,unsigned roll) noexcept;
    bool bullet(double power,unsigned roll) noexcept;
    bool hit(double strength,double forward,double side) noexcept;
    model::DevicePanel devices() const noexcept;
    static constexpr unsigned engine_job=0,cab_job=2,brake_job=3,tyre_job=6;
    static std::uint32_t wear(const Condition&,unsigned job) noexcept;
    static unsigned repair_price(const Condition&,unsigned job) noexcept;
    // Advance the incident clock even when the ordinary engine is stopped.
    void fire_tick() noexcept;

private:
    friend class StationVisit;
    std::array<std::uint32_t,5> damage_ppb_{};
    double engine_=1.;
    model::Fire fire_=model::Fire::clear;
    std::uint32_t charges_used_=0,fire_ticks_=0,exposed_=0;
    void restore_engine() noexcept;
    VehicleUse()=default;
    std::uint32_t slot_=0;
    std::uint64_t initial_mm_=0;
    Equipment options_{};
    double capacity_=0, full_load_s_=0, peak_rpm_=0, decel_=0;
    double fuel_=0, consumed_=0, distance_=0, tyres_=1, brakes_=1, heat_=0;
};

} // namespace reht2::sim
