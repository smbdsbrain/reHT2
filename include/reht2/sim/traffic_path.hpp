#pragma once

#include <reht2/model/traffic_network.hpp>

namespace reht2::sim {

class Fences;
enum class PassBlock { distance, markings, junction, bend, speed, wall, occupied, clear };

struct TrafficPosition {
    std::uint32_t link=0,goal=0;
    bool forward=false;
    double along=0; // distance from the link's first WAY point
};

struct PathProjection {
    double station=0,miss=0;
};

struct Crossing {
    double first,second,clearance;
    bool first_goes;
};

class TrafficPath {
public:
    // Start partway along a physical link. The destination determines which
    // end to approach. A disconnected or forbidden exit is never selected.
    bool start(const model::TrafficNetwork&,std::uint32_t link,double along,std::uint32_t goal);
    // Start exactly at the stand's vertex, including one-way exits.
    bool depart(const model::TrafficNetwork&,std::uint32_t vertex,const model::Location& site,
                const model::TrafficGoal& store);
    // Bind only to the nearest centreline in 3D. A later observation
    // can be scored separately, never used to select the start or route.
    std::optional<double> start_near(const model::TrafficNetwork&,const model::Location&,std::uint32_t goal);
    std::optional<PathProjection> project(const model::TrafficNetwork&,const model::Location&) const;
    // A patrol may return along a legal incoming road at the goal.
    // In this mode only the last kilometre of the old trip is retained.
    bool extend(const model::TrafficNetwork&,std::uint32_t goal,bool allow_return=false);
    // Rebuild only the suffix after the current link. A forced reversal
    // at a dead end is unsafe, so the existing path then holds at the gate.
    bool divert(const model::TrafficNetwork&,double metres);
    double closure_limit(const model::TrafficNetwork&,double metres) const noexcept;
    double length() const noexcept { return steps_.empty() ? 0. : steps_.back().end; }
    std::size_t links() const noexcept { return steps_.size(); }
    TrafficPosition position(double metres) const noexcept;
    std::optional<double> headway(double metres,const TrafficPosition& other) const noexcept;
    // Check the whole manoeuvre, including the return. The left lane
    // must stay clear of walls and junctions throughout the distance.
    PassBlock pass_zone(const model::TrafficNetwork&,double at,double distance,double pace,
                        const Fences*) const;
    static constexpr double lane_change=4.;
    // Two approaches may merge without their offset curves intersecting.
    std::optional<Crossing> merge(double at,double speed,const TrafficPath& other,
                                  double start,double pace,bool tie,
                                  std::optional<bool> priority={}) const noexcept;
    // Reserve lateral space for adjacent branches without a shared vertex.
    std::optional<Crossing> overlap(double at,double speed,const TrafficPath& other,
                                    double start,double pace,bool tie,
                                    std::optional<bool> priority={}) const noexcept;
    // Resolve a potential crossing once for the pair. Both paths must
    // have lane samples covering the next few seconds of travel.
    std::optional<Crossing> crossing(double at,double speed,const TrafficPath& other,
                                     double start,double pace,bool tie,
                                     std::optional<bool> priority={}) const noexcept;
    // Lane samples are generated only for the road about to be driven.
    void prepare_lane(const model::TrafficNetwork&,double metres);
    double limit(double metres) const noexcept;
    model::TruckPose cab(double metres) const noexcept;
    static model::Location point(const model::TrafficLink&,double along) noexcept;
private:
    struct Step {
        TrafficPosition entry;
        double begin,end;
        std::uint32_t vertex;
    };
    struct LanePoint {
        model::Location xyz;
        double limit;
    };
    std::size_t index(double metres) const noexcept;
    bool append(const model::TrafficNetwork&,const model::TrafficGoal&,std::uint32_t vertex,bool allow_return=false);
    model::Location centre(const model::TrafficNetwork&,double metres) const;
    model::Location lane_point(double metres) const noexcept;
    std::vector<Step> steps_;
    std::vector<LanePoint> lane_;
    double base_=0;
    unsigned active_site_=0;
    bool prepared_=false;
    bool freight_=false;
};

} // namespace reht2::sim
