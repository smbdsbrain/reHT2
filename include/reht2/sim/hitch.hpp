#pragma once
#include <reht2/model/wheels.hpp>
#include <reht2/model/variant.hpp>
#include <reht2/sim/collision.hpp>
#include <optional>

namespace reht2::sim {

// TECH geometry is in the model's right, forward, up coordinates. A world
// pose is the vehicle reference on the road, not the kingpin or the axle.
// Distances in metres, angles in radians. The first coupling test uses
// the squared 3D distance between attachment points.
struct HitchLimits {
    static constexpr double range=30, gap_squared=100, height=.3, cosine=.2;
    static constexpr double separation=3, yaw=2.356194490192345, tilt=.7853981633974483;
    static constexpr unsigned lamp_ms=10000, empty_seconds=1200, empty_metres=5000;
};
struct LinkPoint {
    double right=0,forward=0,height=0;
};
struct Coupling {
    LinkPoint saddle,pin;
    double axle=0,saddle_fraction=0;
};
enum class HitchResult : unsigned {
    ready, missing, wrong_type, unavailable, occupied, too_far, height, direction,
    connected, released, broken
};
struct AxleMass {
    double saddle=0,tractor=0,trailer=0;
    double total() const noexcept { return tractor+trailer; }
};

model::Location hitch_point(const model::TruckPose&,LinkPoint) noexcept;
HitchResult hitch_check(const Coupling&,const model::TruckPose&,const model::TruckPose&) noexcept;
// The same payload and braking limits apply to an AI bill and a physical rig.
model::VehicleSpec combined_spec(model::VehicleSpec tractor,const model::VehicleSpec& trailer);
bool offered_together(const model::Variant&,const model::Variant&) noexcept;
bool remove_abandoned(std::uint64_t elapsed,double distance,bool loaded) noexcept;

// The flash clock belongs to the physical tank. A change of owner,
// dropping the load or releasing the pin must not restart it.
struct TankFire {
    static constexpr double normal=35, tipped=20, tilt=.3, scatter=.23, spacing=1.5, tail=2;
    static constexpr unsigned bursts=14;
    std::array<unsigned,bursts> at{};
    unsigned start=0,flashes=0,kicks=0;
    bool lit=false,cluster=false,spent=false;
    bool ignite(unsigned tick,double impulse_per_kg,double up_z) noexcept;
    void advance(unsigned tick) noexcept;
};

class Train {
public:
    static std::optional<Train> make(const model::VehicleSpec& tractor,const model::VehicleSpec& trailer,
                                     const model::WheelRig& front,const model::WheelRig& rear);
    const auto& tractor() const noexcept { return tractor_; }
    const auto& trailer() const noexcept { return trailer_; }
    const auto& rig() const noexcept { return rear_; }
    const auto& link() const noexcept { return link_; }
    bool tanker() const noexcept { return trailer_.trailer_type_raw==3; }
    const TankFire& fire() const noexcept { return fire_; }
    bool strike(unsigned tick,double strength,double up_z=1) noexcept {
        return tanker() && fire_.ignite(tick,strength,up_z);
    }
    void restore_fire(std::uint64_t ignition,std::uint64_t now,bool local_clock=false) noexcept;
    double heat_distance2(const model::TruckPose& cab) const noexcept;
    bool attached() const noexcept { return owner_!=0; }
    unsigned owner() const noexcept { return owner_; }
    bool transfer(unsigned driver) noexcept {
        if (!attached() || !driver || fire_.lit) return false;
        owner_=driver;
        return true;
    }
    const auto& pose() const noexcept { return pose_; }
    double speed() const noexcept { return speed_; }
    double angle() const noexcept { return angle_; }
    double impact() const noexcept { return impact_; }
    unsigned contacts() const noexcept { return contacts_; }
    auto last() const noexcept { return last_; }
    auto released() const noexcept { return released_; }
    unsigned indicator(std::uint32_t tick) const noexcept;
    AxleMass mass(double cargo) const noexcept;
    model::VehicleSpec combined() const;
    model::TruckPose aligned(const model::TruckPose&) const noexcept;
    // A transferred truck is already coupled. Seat it on the new road
    // surface without reapplying the angle limits for a fresh coupling.
    bool seat(const model::TruckPose&,double speed,std::optional<double> articulation={}) noexcept;
    // Predict the unpowered sweep without advancing the joint or fire clock.
    RearSweep sweep(const Motion&) const noexcept;
    bool park(model::TruckPose);
    bool retire(std::uint32_t tick,const model::TruckPose& player,bool loaded) noexcept;
    static const Train* nearest(const model::TruckPose&,const std::vector<Train>&) noexcept;
    HitchResult connect(unsigned driver,const model::TruckPose& cab,double speed=0);
    HitchResult disconnect(unsigned driver,std::uint32_t tick);
    // Loss of contact, excessive articulation and barrier strikes are
    // resolved on the same clock as the powered vehicle.
    bool step(model::TruckPose& cab,double& speed,std::uint32_t tick,double load,
              const Fences* walls=nullptr,double pitch=0,double roll=0) noexcept;
private:
    bool follow(const model::TruckPose&,model::TruckPose&) const noexcept;
    model::VehicleSpec tractor_{},trailer_{};
    model::WheelRig rear_{};
    Coupling link_{};
    TankFire fire_{};
    LinkPoint cab_heat_{},tank_heat_{};
    model::TruckPose pose_{};
    double speed_=0,angle_=0,impact_=0;
    unsigned owner_=0,contacts_=0;
    std::optional<std::uint32_t> released_;
    HitchResult last_=HitchResult::missing;
    bool parked_=false;
};
} // namespace reht2::sim
