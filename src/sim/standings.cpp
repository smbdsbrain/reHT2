#include <reht2/sim/standings.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace reht2::sim {

Carriers drivers(const Market::Fleet& fleet,const Companies* roster,const Market* market,DriverId working) {
    Carriers result;
    for (unsigned parity=0;parity<2;++parity) {
        for (std::size_t i=parity;i<fleet.size() && result.size()<regular_drivers;i+=2) {
            if (fleet[i].id==i && model::driveable(fleet[i]))
                result.push_back({static_cast<DriverId>(result.size()+2),fleet[i].id});
        }
    }
    assign_contracts(result,roster,market,working);
    return result;
}

void assign_contracts(Carriers& result,const Companies* roster,const Market* market,DriverId working) {
    // Existing saves keep contracts by account and vehicle. Match a single
    // independent driver per account, including explicitly invited variants.
    if (roster) for (const auto& pair:roster->accounts()) {
        const auto& a=pair.second;
        if (!a.employer) continue;
        const auto bound=std::find_if(result.begin(),result.end(),[&](const auto& c){return c.account==pair.first;});
        if (bound!=result.end()) {
            bound->occupied=pair.first==working;
            continue;
        }
        const auto variant=a.terms.vehicle.id;
        auto found=std::find_if(result.begin(),result.end(),[&](const Carrier& c) {
            return c.variant==variant && !c.account;
        });
        if (found==result.end()) {
            result.push_back({static_cast<DriverId>(result.size()+2),variant});
            found=result.end()-1;
        }
        found->account=pair.first;
        found->employer=a.employer;
        found->occupied=pair.first==working;
    }
    if (market) for (const auto& s:market->stands()) {
        // A departure is still a physical car until its stand is released.
        if (!s.hire_until) continue;
        auto waiting=std::find_if(result.begin(),result.end(),[&](const Carrier& c) {
            return c.variant==s.variant && !c.occupied && !c.account;
        });
        if (waiting!=result.end()) waiting->occupied=true;
    }
}

double Standings::share(DriverId id) const noexcept {
    if (total) for (const auto& f:leaders)
        if (f.id==id) return static_cast<double>(f.grams)/static_cast<double>(total);
    return 0.;
}

std::optional<Money> Standings::advance(const model::Variant& v,DriverId human) const noexcept {
    if (!model::driveable(v) || !v.price) return {};
    return std::llround((1.+4.*share(human))*v.price*(10000000./1024.));
}

std::optional<Standings> standings(const Market::Fleet& fleet,const Carriers& active) {
    if (active.size()>4096) return {};
    Standings out;
    std::map<DriverId,std::size_t> leaders;
    std::set<DriverId> ids;
    for (const auto& c:active) {
        if (!c.id || !ids.insert(c.id).second || c.variant>=fleet.size() ||
            fleet[c.variant].id!=c.variant || !model::driveable(fleet[c.variant])) return {};
        if (c.employer) continue;
        leaders.emplace(c.id,out.leaders.size());
        out.leaders.push_back({c.id,c.logo,0,0});
    }
    for (const auto& c:active) {
        auto f=leaders.find(c.employer ? c.employer : c.id);
        if (f==leaders.end()) return {}; // orphan, cycle or nested contract
        auto& team=out.leaders[f->second];
        const auto kg=fleet[c.variant].capacity.kg;
        if (!(kg>=0 && kg<=1000000.)) return {};
        const auto weight=static_cast<std::uint64_t>(std::llround(kg*1000.));
        out.total+=weight;
        team.grams+=weight;
        ++team.vehicles;
    }
    // The threshold is inclusive and must not be tested on a rounded HUD value.
    if (out.total) for (const auto& f:out.leaders)
        if (f.grams*100>=out.total*51) out.winner=f.id;
    return out;
}

} // namespace reht2::sim
