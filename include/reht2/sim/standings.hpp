#pragma once

#include <reht2/sim/company.hpp>
#include <reht2/sim/market.hpp>

namespace reht2::sim {

// The local roster number, an EVehicles row and a personnel account are
// independent. In particular player 1 can have the same variant as an AI.
struct Carrier {
    DriverId id=0;
    std::uint32_t variant=0;
    DriverId employer=0,account=0;
    bool occupied=false;
    unsigned logo=0;
};

using Carriers=std::vector<Carrier>;
constexpr unsigned regular_drivers=50;
Carriers drivers(const Market::Fleet&,const Companies* roster=nullptr,const Market* market=nullptr,
                 DriverId working=0);

void assign_contracts(Carriers&,const Companies*,const Market*,DriverId working);

struct FirmShare {
    DriverId id;
    unsigned logo,vehicles;
    std::uint64_t grams;
};

struct Standings {
    std::uint64_t total=0;
    std::vector<FirmShare> leaders;
    DriverId winner=0;
    double share(DriverId id) const noexcept;
    // The advance covers 10 km. Only the human's market share enters the rate.
    std::optional<Money> advance(const model::Variant&,DriverId human=1) const noexcept;
};

// Each primary vehicle contributes its TECH payload exactly once. A trailer
// affects load volume but never supplies a second contribution to the table.
std::optional<Standings> standings(const Market::Fleet&,const Carriers&);

} // namespace reht2::sim
