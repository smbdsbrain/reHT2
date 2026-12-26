#include <reht2/sim/economy.hpp>
#include <reht2/sim/commerce.hpp>

#include <algorithm>
#include <limits>
#include <tuple>

namespace reht2::sim {

HireStatus Competition::offer(DriverId boss,DriverId worker,std::uint64_t at,const Carriers& pool,
                              const Standings& table,unsigned player_logo) {
    if (boss==worker) return HireStatus::self;
    const auto member=[&](DriverId id) {
        return std::find_if(pool.begin(),pool.end(),[&](const auto& c){return c.id==id;});
    };
    const auto a=member(boss),b=member(worker);
    const auto* employee=firms.find(worker);
    if (!firms.find(boss) || !employee || a==pool.end() || b==pool.end()) return HireStatus::unknown;
    if (a->occupied || b->occupied || a->account || b->account || employee->employer || employee->logo ||
        firms.find(boss)->employer || (history.staff.carrier==worker && at<history.staff.left))
        return HireStatus::busy;
    if (player_logo>8) return HireStatus::no_logo;
    const auto fee=table.advance(employee->terms.vehicle);
    if (!fee) return HireStatus::ineligible;
    // A failed offer must not overwrite the old driver's prepaid terms.
    auto next_firms=firms;
    if (!next_firms.quote(worker,*fee)) return HireStatus::ineligible;
    const auto result=next_firms.hire(boss,worker,at,true,player_logo ? 1u<<player_logo : 0);
    if (result==HireStatus::hired) {
        firms=std::move(next_firms);
        auto& move=history.staff;
        if (worker==move.carrier && !move.company && at>=move.left) {
            move.company=boss;
            move.joined=at;
            move.fee=*fee;
        }
    }
    return result;
}

bool Competition::shop(Market& market,const Market::Fleet& fleet,Carriers& pool,std::uint64_t at,
                       const std::vector<DriverId>& protected_cabs,std::optional<unsigned> node) {
    if (history.sales==std::numeric_limits<std::uint32_t>::max()) return false;
    // Select before touching either the stock or a wallet. One decision
    // cycle settles one car. Other customers keep their money and rig.
    struct Bid {
        double gain;
        Money cost;
        unsigned node,variant;
        DriverId driver;
        bool better(const Bid& b) const noexcept {
            if (gain!=b.gain) return gain>b.gain;
            return std::tie(cost,node,driver)<std::tie(b.cost,b.node,b.driver);
        }
    };
    std::vector<Bid> bids;
    for (const auto& c:pool) {
        const auto* a=firms.find(c.id);
        if (!a || a->cash<0 || a->employer || c.account || c.occupied || c.employer ||
            a->terms.vehicle.id!=c.variant || c.variant>=fleet.size() ||
            std::find(protected_cabs.begin(),protected_cabs.end(),c.id)!=protected_cabs.end()) continue;
        const auto& current=a->terms.vehicle;
        if (!model::driveable(current) || !current.price || current.kind==model::VehicleKind::tractor) continue;
        const auto value=appraise(current,{}).total();
        std::optional<Bid> best;
        for (const auto& listing:market.stands()) {
            if (listing.ordered || listing.hire_until || !listing.site.enabled ||
                listing.site.kind!=model::SiteKind::market || (node && *node!=listing.site.node) ||
                listing.variant>=fleet.size()) continue;
            const auto& v=fleet[listing.variant];
            if (v.id!=listing.variant || v.id==c.variant || !v.price || !model::driveable(v) ||
                v.kind!=model::VehicleKind::lorry || !(v.capacity.kg>current.capacity.kg) ||
                !(v.capacity.kg<=1.e6) || !(v.capacity.m3>0)) continue;
            // A stand selling a second copy of an existing variant is
            // legitimate. Avoid conflicting driver-for-hire listings by
            // keeping an unambiguous EVehicles key in this pilot policy.
            if (std::any_of(pool.begin(),pool.end(),[&](const auto& row){return row.variant==v.id;})) continue;
            const auto cost=appraise(v,{}).total()-value;
            if (cost>a->cash || (cost<0 && a->cash>std::numeric_limits<Money>::max()+cost)) continue;
            const Bid bid{v.capacity.kg-current.capacity.kg,cost,listing.site.node,v.id,c.id};
            if (!best || bid.better(*best)) best=bid;
        }
        if (best) bids.push_back(*best);
    }
    if (bids.empty()) return false;
    const auto& win=*std::min_element(bids.begin(),bids.end(),[](auto& a,auto& b){return a.better(b);});
    const auto count=std::count_if(bids.begin(),bids.end(),[&](auto& b){return b.node==win.node;});
    auto driver=std::find_if(pool.begin(),pool.end(),[&](auto& c){return c.id==win.driver;});
    auto accounts=firms.accounts();
    auto& owner=accounts.at(win.driver);
    owner.cash-=win.cost;
    owner.terms.vehicle=fleet[win.variant];
    Companies updated;
    if (!updated.restore_competition(std::move(accounts)) || !market.remove(win.node)) return false;
    history.last={at,win.driver,win.node,driver->variant,win.variant,static_cast<unsigned>(count),win.cost};
    history.replacements[win.driver]=win.variant;
    ++history.sales;
    driver->variant=win.variant;
    firms=std::move(updated);
    return true;
}

} // namespace reht2::sim
