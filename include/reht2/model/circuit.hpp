#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::model {

// Distance increases in the active StartKey direction and wraps at
// finishN_all. Checkpoint numbers are B3D action arguments, not RNOD names.
struct CircuitGate {
    std::string room;
    Location centre{};
    double nx=0,ny=0,offset=0,station=0,left=0,right=0;
    double side(const Location& p) const noexcept { return p[0]*nx+p[1]*ny+offset; }
};
struct CircuitGrid {
    TruckPose pose{};
    Location parking{};
    double station=0;
};
struct TrackFace {
    std::array<Location,3> points;
    unsigned material;
};
struct Circuit {
    unsigned direction=0;
    std::uint64_t key=0;
    Itinerary lap;
    std::array<CircuitGrid,8> grid{};
    std::array<CircuitGate,5> gates{};
    CircuitGate entrance; // paired B3D action 26 on the access road
    std::array<Location,3> nodes{};
    std::array<double,3> node_m{};
    std::array<Location,2> rollers{};
    std::vector<TrackFace> surface;
    std::vector<Fence> walls;
    std::size_t stand_walls=0;
};

} // namespace reht2::model
