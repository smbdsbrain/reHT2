#pragma once

#include <reht2/model/delivery.hpp>

#include <map>
#include <utility>

namespace reht2::sim {

// Pose is the cab reference, not the midpoint of the load bed.
inline constexpr double hull_radius(model::Body body) noexcept {
    return body==model::Body::car ? .95 : 1.23;
}

// Pin and axle are offsets from the tractor, at both ends of a tick.
// No pointer into a live Train survives an impulse, handover or replay.
struct RearSweep {
    struct End { double x=0,y=0,z=0,yaw=0; };
    End from{},to{};
    double span=0;
    explicit operator bool() const noexcept { return span>0; }
    double reach() const noexcept;
    model::TruckPose axle(const model::TruckPose& cab) const noexcept;
};

struct Motion {
    model::TruckPose from{}, to{};
    double mass{}, speed{};
    model::Body body=model::Body::truck;
    RearSweep rear{};
    double reach() const noexcept { return rear ? rear.reach() : 8.; }
};

struct Contact {
    double time=1, nx=0, ny=0, impulse=0;
    double x=0, y=0;
    bool rear_a=false,rear_b=false;
    explicit operator bool() const noexcept { return impulse>0; }
};

// Each segment is indexed only once at setup. Queries cover the swept cab and tail.
class Fences {
public:
    bool build(std::vector<model::Fence> walls);
    std::size_t size() const noexcept { return walls_.size(); }
    bool clear(const model::TruckPose& p, double radius) const noexcept;
    Contact resolve(Motion& motion) const noexcept;
private:
    std::vector<model::Fence> walls_;
    std::map<std::pair<int,int>,std::vector<std::uint32_t>> cells_;
    Contact earliest(const Motion&) const noexcept;
};

// Impulse is in N s. Divide by the affected truck's loaded mass to obtain delta-v.
Contact collide(Motion& a,Motion& b) noexcept;

} // namespace reht2::sim
