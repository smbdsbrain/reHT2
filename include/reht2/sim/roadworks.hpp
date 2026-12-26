#pragma once

#include <reht2/sim/collision.hpp>
#include <reht2/model/traffic_network.hpp>

namespace reht2::sim {

// Both coordinates are signed in the frame of the affected approach.
struct WorkLane {
    double along=0.,side=0.,alignment=0.;
    bool inside=false;
    static WorkLane project(const model::RoadSite&,const model::TruckPose&) noexcept;
    // Leftward change of lane in the driver's own frame.
    double adjust(const model::RoadSite&) const noexcept;
    double limit(const model::RoadSite&) const noexcept;
};

using model::RoadPhase;

class RoadWorks {
public:
    static constexpr unsigned attempts=5;
    static constexpr std::uint64_t first_tick=600*model::hz;
    bool prepare(model::TrafficNetwork&,std::uint32_t seed);
    // Absolute simulation clock. A missed window still draws a new period.
    bool update(model::TrafficNetwork&,std::uint64_t now,const model::Location* player);
    // Inspecting a scene may start in the middle of a closure or remove it.
    bool select(model::TrafficNetwork&,unsigned number);
    RoadPhase phase(std::uint64_t clock) const noexcept;
    bool restore(model::TrafficNetwork&,const RoadPhase&);
    Contact resolve(Motion& motion) const noexcept;
    bool clear(const model::TruckPose&,double radius) const noexcept;
    static bool distant(const model::Location&,const model::Location&) noexcept;
    static unsigned interval(std::uint32_t draw) noexcept;
    std::uint64_t next() const noexcept { return next_; }
    unsigned events() const noexcept { return changes_; }
    unsigned tries() const noexcept { return tries_; }
    unsigned deferred() const noexcept { return deferred_; }
    unsigned draws() const noexcept { return draws_; }
    unsigned switches() const noexcept { return cycles_; }
private:
    std::array<std::uint32_t,55> random_{};
    unsigned cursor_=0;
    std::uint32_t draw() noexcept;
    std::uint64_t next_=first_tick;
    unsigned cycles_=0,changes_=0,deferred_=0,tries_=0,draws_=0;
    std::vector<Fences> geometry_;
    unsigned active_=0;
};

} // namespace reht2::sim
