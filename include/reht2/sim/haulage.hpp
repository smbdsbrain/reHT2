#pragma once

#include <reht2/sim/depot.hpp>
#include <reht2/sim/race.hpp>

#include <functional>
#include <map>

namespace reht2::sim {

// A carrier keeps its own bill after the player has settled. The route
// contains only the remaining road, in world millimetres. No clock or
// payment is inferred from another participant's result.
struct Haul {
    static constexpr unsigned max_marks=16384;
    static constexpr std::uint64_t units=9*model::hz; // units/mm at 50 km/h
    static constexpr std::uint64_t step_units=125000;
    unsigned code=0,target=0,cargo=0;
    std::uint64_t ticket=0,due=0;
    double rate=0,value=0,integrity=1,quantity=0;
    model::Itinerary road;
    model::TruckPose cab{};
    RivalMotion motion{};
    std::vector<double> bends; // derived lazily on the first physical visit
    double speed=0;
    std::uint64_t progress=0,travel=0;
    unsigned arrival_mm=0;
    bool arrived=false;
    // Articulation belongs to the bill's own rig between local visits.
    double rear_angle=0;
    std::uint64_t ignition=0; // world tick of the first tanker strike, zero if clear
    bool append_mark(model::Location);
    bool rebuild();

    bool valid(std::uint64_t now) const noexcept;
    double metres() const noexcept { return static_cast<double>(travel)/units*.001; }
    bool burning(std::uint64_t now) const noexcept;
    Money payment(bool first=false) const noexcept;
    // Returns the number of ticks used. A stopped clock never completes a job.
    std::optional<std::uint64_t> advance(std::uint64_t ticks,const model::Location* observer=nullptr,
                                         double headway=1e9);
    static std::optional<Haul> load(const DepotCard&,const model::Itinerary&,std::uint64_t now);
    static std::optional<Haul> resume(const model::Itinerary&,const Rival&,unsigned cargo,
                                       std::uint64_t due);
};

// No store, catalogue or function object belongs in a snapshot.
struct FreightDesk {
    DepotBoard board;
    const model::DepotMap& map;
    const std::vector<model::VehicleSpec>& specs;
    std::function<std::optional<model::Itinerary>(unsigned,unsigned)> plan;
    std::optional<model::VehicleSpec> vehicle(const model::Variant&,const model::Variant* trailer) const;
    std::optional<Haul> choose(const model::Variant&,unsigned town,std::uint64_t now,
                               std::uint32_t& seed,const model::Variant* trailer=nullptr,
                               unsigned blocked=0) const;
};

// Empty transfer between a parked driver's offer and a local loading bay.
// The bill and its deadline are created only after the truck has stopped.
struct YardTransfer {
    unsigned code=0;
    std::uint64_t start=0;
    model::Location from{},to{};
    unsigned duration() const noexcept;
    std::uint64_t finish() const noexcept { return start+duration(); }
    bool valid(unsigned town,std::uint64_t now) const noexcept;
    double metres(std::uint64_t now) const noexcept;
    double speed(std::uint64_t now) const noexcept;
    model::TruckPose at(std::uint64_t now) const noexcept;
    std::optional<Haul> collect(const FreightDesk&,const model::Variant&,std::uint64_t now,
                                const model::Variant* trailer=nullptr) const;
};

struct Hauler {
    unsigned town=0;
    std::uint64_t ready=0;
    std::uint32_t seed=0,delivered=0,expired=0;
    std::optional<Haul> run;
    std::optional<YardTransfer> transfer{};
};
using Haulage=std::map<DriverId,Hauler>;

} // namespace reht2::sim
