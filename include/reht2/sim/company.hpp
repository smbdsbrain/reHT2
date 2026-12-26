#pragma once

#include <reht2/model/variant.hpp>
#include <reht2/sim/licences.hpp>

#include <map>

namespace reht2::sim {

using DriverId=std::uint32_t;
using Money=std::int64_t; // millionths, as in the delivery ledger

struct Candidate {
    model::Variant vehicle;
    Money fee=0; // advance for one 10 km period
    Money equipment=0, cargo=0;
    bool indexed=false; // use the current share for consumption and renewal
    std::optional<Money> cost() const noexcept;
};

enum class HireStatus {
    hired, declined, unknown, self, busy, ineligible, no_licence, funds, no_logo, overflow
};
enum class ReleaseStatus { released, declined, inactive, overflow };
struct Release {
    ReleaseStatus status;
    Money returned=0;
};
enum class WorkStatus { active, left, inactive, overflow };
struct WorkResult {
    WorkStatus status;
    std::uint64_t renewals=0;
    Money paid=0, returned=0, expense=0;
};

struct Account {
    Money cash=0;
    Licences licences{};
    Candidate terms{};
    DriverId employer=0;
    unsigned logo=0;
    std::uint32_t used_mm=0;
    // Millionths of money times period_mm, exact even over many short steps.
    std::uint64_t credit=0;
};

class Companies {
public:
    static constexpr std::uint32_t period_mm=10000000;
    bool add(DriverId id,Money cash,Candidate terms={},Licences licences={});
    const Account* find(DriverId id) const noexcept;
    std::size_t employees(DriverId owner) const noexcept;
    std::size_t expire(std::uint64_t tick);
    HireStatus hire(DriverId owner,DriverId worker,std::uint64_t tick,bool confirm=true,unsigned reserved_logo=0);
    Release release(DriverId owner,DriverId worker,bool confirm=true,bool written_off=false);
    bool dismiss(DriverId owner,DriverId worker) {
        return release(owner,worker).status==ReleaseStatus::released;
    }
    // Physical distance, excluding teleports and wheel slip. May cross many periods.
    WorkResult travel(DriverId worker,std::uint64_t distance_mm,Money current=0,Money expense=0);
    bool post(DriverId,Money amount);
    bool quote(DriverId,Money advance);
    bool restore_competition(std::map<DriverId,Account> accounts);
    bool settle_order(DriverId worker, Money amount);
    const auto& accounts() const noexcept { return accounts_; }
    // Restore a single player's accounts between deliveries. Reject inconsistent
    // ownership and contracts before replacing any existing state.
    bool restore(DriverId player,std::map<DriverId,Account> accounts);
    bool receive(DriverId owner,Money opening,Money balance,std::uint64_t now,
                 std::uint64_t licence_until,unsigned count=1);
private:
    std::map<DriverId,Account> accounts_;
    unsigned available_logo(unsigned reserved) const noexcept;
};
} // namespace reht2::sim
