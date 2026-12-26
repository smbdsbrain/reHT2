#pragma once

#include <reht2/model/navigation.hpp>
#include <reht2/model/roadworks.hpp>
#include <limits>
#include <map>

namespace reht2::model {

// All seven observed destinations share one copy of the directed road geometry.
// Indices in next[] address vertices. node is the independent RNOD ordinal.
struct TrafficLink {
    std::uint32_t a=0,b=0,flags=0,road_class=0;
    double width=0;
    std::string room;
    std::vector<RoadLink::Mark> marks;
    // A caller can forbid passing even on a wide, straight section.
    // WAY direction flags alone do not describe the painted centre line.
    bool no_passing=false, junction_a=false, junction_b=false;
    double length() const noexcept { return marks.empty() ? 0. : marks.back().metres; }
    bool closed_by_slide=false;
    bool legal(bool forward) const noexcept {
        return !closed_by_slide && !(flags & (64u | (forward ? 8u : 4u)));
    }
    double weight() const noexcept { return road_class==2 ? 1.5 : road_class==3 ? 2. : 1.; }
};

// The survey shares WAY link ordinals with traffic, without destination tables.
struct RoadSurvey {
    std::uint64_t dataset=0;
    std::vector<TrafficLink> links;
    std::vector<std::uint32_t> anchors;
    std::vector<std::pair<std::uint32_t,std::uint32_t>> seams;
};

struct TrafficGoal {
    struct Next {
        // Negative cost denotes an unreachable vertex. At a destination the
        // cost is zero and there is no further drivable link.
        double cost=-1;
        std::uint32_t link=std::numeric_limits<std::uint32_t>::max();
        bool forward=false;
    };
    std::uint32_t node=0,vertex=0;
    Location point{};
    std::vector<Next> next;
    unsigned store=0; // Numeric suffix of node_store_####, for freight only.
};

struct SignalPlane {
    double x=0,y=0,z=0,offset=0;
    double side(const TruckPose& p) const noexcept {
        return x*p.x+y*p.y+z*p.z+offset;
    }
};

struct SignalArm {
    std::array<SignalPlane,6> bounds{};
    SignalPlane line{};     // Event selector (type 9).
    SignalPlane distance{}; // Driver input (action 29), sometimes displaced.
    std::uint32_t code=0;
};

struct TrafficSignals {
    // Rooms sharing a physical intersection can have different clip planes.
    using Junction=std::array<SignalArm,4>;
    std::map<std::string,Junction> rooms;
    std::uint32_t offset=0;
};

struct WaterZone {
    double level=0;
    std::optional<SignalPlane> bound{};
    bool negative=false;
    std::string selector;
    unsigned frame=0;
    bool covers(const TruckPose& p,unsigned selected,bool lower) const noexcept {
        if (!selector.empty() && frame!=selected) return false;
        if (bound && (bound->side(p)<0)!=negative) return false;
        return p.z<level-(lower ? 1. : 0.);
    }
};

struct RoadWater {
    std::map<std::string,std::vector<WaterZone>> rooms;
    std::map<std::string,unsigned> frames;
    bool lower=false;
    bool submerged(const std::string& room,const TruckPose& cab) const {
        const auto group=rooms.find(room);
        if (group==rooms.end()) return false;
        for (const auto& zone:group->second) {
            const auto key=frames.find(zone.selector);
            if (zone.covers(cab,key==frames.end() ? 0u : key->second,lower)) return true;
        }
        return false;
    }
};

struct ParkingNetwork {
    struct Stand { std::uint32_t node,vertex; };
    std::vector<Stand> stands;
    // Keep freight choices out of the through traffic RNG and target list.
    std::vector<TrafficGoal> stores;
};

struct TrafficDetour {
    std::uint32_t blocked=0;
    std::vector<TrafficGoal> goals,stores;
};

struct TrafficNetwork {
    std::uint64_t dataset=0;
    std::string closed;
    std::vector<TrafficLink> links;
    std::vector<TrafficGoal> goals;
    TrafficSignals signals{};
    std::optional<ParkingNetwork> parking{};
    RoadWater water{};
    std::optional<RoadEvents> events{};
    std::vector<TrafficDetour> detours{};
};

} // namespace reht2::model
