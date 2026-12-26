#pragma once

#include <reht2/model/delivery.hpp>
#include <map>

namespace reht2::model {

struct Roller {
    std::uint32_t node=0;
    Location position{};
    double yaw=0;
};

enum class Hazard { rockfall, flood, construction, lane };

struct LaneShift {
    bool closed=false,taper=false,from_a=false;
    double length=0.;
    double blend(double along) const noexcept;
    double offset(double along,double normal) const noexcept;
};

struct SlideFrame {
    using Face=std::array<Location,3>;
    Location low{},high{};
    std::vector<Face> rock,road;
    std::vector<Location> signs;
};

struct Rockfall {
    std::array<Location,2> ends{};
    std::array<SlideFrame,2> frames{};
    std::uint32_t link=~std::uint32_t{0};
    bool matches(const Location& a,const Location& b) const noexcept {
        return (a==ends[0] && b==ends[1]) || (a==ends[1] && b==ends[0]);
    }
};

struct RoadSite {
    std::string id,key,other_key;
    Hazard kind=Hazard::rockfall;
    Location centre{},focus{};
    // Unit tangent pointing in the direction of the closed carriageway.
    double dx=0.,dy=0.,half=0.;
    std::vector<Roller> rollers;
    std::vector<Location> signs,workers,welds;
    std::vector<Fence> walls;
    std::optional<Rockfall> fall;
    std::map<std::pair<std::uint32_t,bool>,LaneShift> lanes;
    const LaneShift* guide(std::uint32_t link,bool forward) const noexcept {
        const auto it=lanes.find({link,forward});
        return it==lanes.end() ? nullptr : &it->second;
    }
};

struct RoadPhase {
    std::uint64_t clock=0,next=0;
    std::uint32_t active=0,cursor=0,cycles=0,changes=0,deferred=0,tries=0,draws=0;
    std::array<std::uint32_t,55> random{};
};

struct RoadEvents {
    std::optional<RoadPhase> resume;
    std::vector<Roller> permanent;
    std::vector<RoadSite> sites;
    // Zero denotes an open road. Site numbers are one-based in OBSS order.
    unsigned active=0;
    std::uint64_t clock=0;
    const RoadSite* current() const noexcept {
        return active && active<=sites.size() ? &sites[active-1] : nullptr;
    }
};

} // namespace reht2::model
