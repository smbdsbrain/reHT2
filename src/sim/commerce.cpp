#include <reht2/sim/commerce.hpp>
#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::sim {
namespace {
constexpr Money unit=1000000;
using Kind=model::SiteKind;
double distance(const model::Location& a,const model::Location& b) noexcept {
    return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
}

struct Family {
    std::vector<std::uint32_t> ids;
    double weight=0;
};
} // namespace

Title Title::at(Kind kind) noexcept {
    return {kind==Kind::used,kind==Kind::stolen || kind==Kind::hidden};
}

Valuation appraise(const model::Variant& v,Title title,const Condition* c,const model::ShopTable* table) noexcept {
    Valuation a;
    if (!model::driveable(v) || (c && (c->slot!=v.slot || !c->valid()))) {
        a.complete=false;
        return a;
    }
    a.base=title.price(v.price);
    if (!c) return a;
    const auto flags=c->equipment.buttons();
    for (unsigned i=0;i<model::option_resource.size();++i) if (flags&(1u<<i)) {
        if (!table || !table->prices[i]) a.complete=false;
        else a.parts+=Money(table->prices[i])*unit;
    }
    // The damage factor in the original is supplied by the active vehicle.
    // Approximate it by the seven independent wear readings in VehicleUse.
    std::uint64_t damage=0;
    for (unsigned i=0;i<=VehicleUse::tyre_job;++i) damage+=VehicleUse::wear(*c,i);
    a.damage=static_cast<Money>(damage)*5;
    return a;
}

Money broker_fee(const model::Location& p) noexcept {
    const auto d=std::min(distance(p,{-1720.,3950.,3.}),distance(p,{-3000.,-4715.,20.}));
    if (!(d>=0 && d<=1.e6)) return 0;
    return std::llround((6600.+d*.66)*unit);
}

double assortment_weight(unsigned count,std::uint32_t price) noexcept {
    return 1./(std::abs(static_cast<double>(price)-count*4545.454545454546)+1000.);
}

bool failed_order(unsigned roll) noexcept { return roll<700000; }

std::optional<CarOffer> catalogue(const Market& market,const SalesDesk& agent,
                                  const model::DealerCatalog& all,const Market::Fleet& fleet) {
    if (!agent.seller || !broker_fee(agent.position)) return {};
    // The broker can be a moving cab. Pick the nearest remote handover
    // point to that cab, not to the player's current GPS coordinates.
    const auto& sites=market.sites();
    const auto& stands=market.stands();
    const auto seller=std::find_if(stands.begin(),stands.end(),[&](const auto& s) {
        return agent.seller==(0x80000000u|s.site.node) && agent.revision==s.variant && !s.hire_until &&
            !s.ordered && agent.position==s.site.position && agent.mafia==Title::at(s.site.kind).stolen;
    });
    if (seller==stands.end() && (!agent.mafia || (agent.seller&0x80000000u))) return {};
    const auto occupied=[&](std::uint32_t node) {
        return std::any_of(stands.begin(),stands.end(),[&](const auto& s){return s.site.node==node;});
    };
    const model::ParkingSite* point=nullptr;
    auto best=std::numeric_limits<double>::infinity();
    unsigned breadth=0;
    for (const auto& p:sites) if (p.kind==Kind::market) {
        if (seller!=stands.end() && p.enabled && seller->site.district==p.district) ++breadth;
        if (p.enabled || occupied(p.node)) continue;
        const auto d=distance(agent.position,p.position);
        if (d>500. && (d<best || (d==best && point && p.node<point->node))) {
            point=&p;
            best=d;
        }
    }
    if (!point) return {};
    // WAY provides the ordinary bays, but the per-market assortment
    // count is a separate scenario parameter. Use bay count as a proxy.
    breadth=std::max(1u,breadth);
    CarOffer result{agent,*point,agent.mafia ? broker_fee(agent.position) : 300*unit*breadth,
                    {},{seller!=stands.end() && seller->site.kind==Kind::used,agent.mafia}};
    std::vector<Family> candidates;
    for (const auto& family:all.models) {
        Family f;
        for (auto id:family) if (id<fleet.size() && fleet[id].id==id && model::driveable(fleet[id])) {
            f.ids.push_back(id);
            f.weight+=assortment_weight(breadth,fleet[id].price);
        }
        if (!f.ids.empty()) candidates.push_back(std::move(f));
    }
    if (candidates.empty()) return {};
    // Browsing, changing colour and rescanning must never advance the
    // world's random stream or change stock under a stationary dealer.
    auto state=agent.seller*0x9e3779b9u+agent.revision;
    while (!candidates.empty() && (agent.mafia || result.selection.models.size()<breadth)) {
        std::size_t selected=0;
        if (!agent.mafia) {
            double total=0;
            for (const auto& f:candidates) total+=f.weight;
            state=1664525u*state+1013904223u;
            auto draw=total*static_cast<double>(state)/4294967296.;
            while (selected+1<candidates.size() && draw>=candidates[selected].weight)
                draw-=candidates[selected++].weight;
        }
        result.selection.models.push_back(std::move(candidates[selected].ids));
        candidates.erase(candidates.begin()+static_cast<std::ptrdiff_t>(selected));
    }
    return result;
}
} // namespace reht2::sim
