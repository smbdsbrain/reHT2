#pragma once

#include <reht2/sim/haulage.hpp>

namespace reht2::sim {

// IDs name current world drivers. Driver 1 is the human. Contacts from
// the previous tick follow the trucks when the drivers trade places.
struct TouchPair {
    DriverId a=0,b=0;
    double nx=0,ny=0;
};
struct FleetImpact {
    std::uint64_t tick=0;
    DriverId a=0,b=0;
    Contact hit;
    double first=0,second=0; // change in velocity of each loaded body
};
struct Contacts {
    std::uint64_t count=0,lost=0;
    FleetImpact last;
    std::vector<TouchPair> touching;
    void exchange(DriverId a,DriverId b) noexcept;
    void remove(DriverId id) noexcept;
};

// Keep stable driver order. Each body contains one free sweep and one
// resolved sweep, even if it is involved in several contacts on a tick.
struct MovingTruck {
    DriverId id;
    Motion motion;
    Contact peak{};
    bool street_peak=false;
    bool rear_peak=false;
    double strength() const noexcept { return peak ? peak.impulse/motion.mass : 0.; }
};
// Slots exist only for the life of a race. Never serialize them as driver
// ids. A new occupant of a traffic slot cannot inherit a pending touch.
struct RoadContacts {
    static constexpr DriverId racers=regular_drivers+2, traffic=racers+12,
                              wall=traffic+TrafficStream::slots;
    Contacts mixed;
    std::uint64_t racers_hit=0,traffic_hit=0,walls_hit=0,lost=0;
    // Collisions by physical part, without adding pseudo-drivers to the ledger.
    std::uint64_t rears=0,both=0,tanks=0;
    std::array<std::uint32_t,TrafficStream::slots> revision{};
    std::array<std::uint64_t,racers> wall_tick{};
    void occupant(unsigned slot,std::uint32_t current) noexcept;
};
struct RoadHit {
    std::size_t a,b; // indices in this tick's vector of motions
    Contact hit;
    double before_a,before_b;
    bool begin;
};
struct RoadFrame {
    std::vector<MovingTruck>& trucks;
    Contacts& permanent;
    std::uint64_t tick;
    RoadContacts& road;
    std::vector<RoadHit> hits{};
};
bool resolve_fleet(std::vector<MovingTruck>&,Contacts&,std::uint64_t tick);
bool resolve_road(RoadFrame&);

} // namespace reht2::sim
