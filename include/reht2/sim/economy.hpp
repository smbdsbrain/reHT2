#pragma once
#include <reht2/sim/standings.hpp>
#include <reht2/model/delivery.hpp>
#include <map>

namespace reht2::sim {
// A negative transaction queues a one-shot check. The balance is sampled
// again when the task runs, strictly after the deadline.
struct Debt {
    static constexpr std::uint64_t delay=8*model::hz;
    std::vector<std::uint64_t> checks;
    bool bankrupt=false;
    bool schedule(std::uint64_t now);
    bool run(std::uint64_t now, Money balance);
    bool valid(std::uint64_t now,Money balance) const;
};

// Per-metre operating costs for other carriers. Round once per movement.
std::optional<Money> operating_cost(double factor,double metres,bool employed) noexcept;

struct CareerLeg {
    DriverId driver=0;
    std::uint64_t at=0;
    double metres=0;
    Money receipt=0;
    bool completed=false;
    std::uint64_t prize_until=0;
    double previous_metres=0;
};

// A used posting and a change of employer are distinct events. A hire
// can only follow the end of the earlier contract, never interrupt it.
struct StaffChange {
    DriverId carrier=0,account=0,company=0;
    std::uint64_t left=0,joined=0;
    Money fee=0;
    bool dismissed=false;
};
struct FleetPurchase {
    std::uint64_t at=0;
    DriverId buyer=0;
    unsigned node=0,before=0,after=0,contenders=0;
    Money paid=0;
};
struct BusinessHistory {
    bool buyers=false;
    std::uint64_t victory=0;
    std::uint32_t sales=0;
    FleetPurchase last;
    StaffChange staff;
    // Primary vehicles before any subsequent exchange of cabs.
    std::map<DriverId,unsigned> replacements;
    bool saved() const noexcept { return buyers || victory || sales || staff.carrier; }
};

// AI account keys are stable carrier numbers, separate from player staff IDs.
struct Competition {
    static constexpr std::uint64_t interval=30*model::hz;
    static constexpr std::uint64_t growth=42000ull*model::hz;
    static constexpr Money starting_cash=40000000000ll;
    Companies firms{};
    std::map<DriverId,unsigned> wins{};
    std::uint64_t next=0;
    std::uint32_t seed=0;
    unsigned threshold=7;
    BusinessHistory history{};
    HireStatus offer(DriverId boss,DriverId worker,std::uint64_t at,const Carriers& pool,
                     const Standings& table,unsigned player_logo);
    // Evaluate a public listing against all available independent carriers.
    // The automatic shopping policy is opt-in until observed in Steam.
    bool shop(Market&,const Market::Fleet&,Carriers&,std::uint64_t at,
              const std::vector<DriverId>& protected_cabs,std::optional<unsigned> node={});

    bool open(const Market::Fleet&,std::uint64_t now,std::uint32_t initial);
    bool owns(std::uint32_t variant) const noexcept;
    unsigned logos() const noexcept;
    void assign(Carriers&) const;
    bool post_leg(const CareerLeg&, const Standings&);
    unsigned allowance(std::uint64_t at) const noexcept;
    // Run hiring decisions between events. Only idle, independent drivers
    // are eligible. The activity supplied by the session includes parking.
    bool advance(std::uint64_t until,const Carriers&,const Standings&,unsigned player_logo);
private:
    bool recruit(std::uint64_t now,const Carriers&,const Standings&,unsigned player_logo);
};
} // namespace reht2::sim
