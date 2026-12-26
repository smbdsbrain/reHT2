#include <reht2/session/load_sheet.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
using std::to_string;
std::int64_t micro(double amount) { return std::llround(amount*1.e6); }
std::string two(std::uint64_t n) { return (n<10 ? "0" : "")+to_string(n); }
std::string decimal(double amount) {
    const auto v=std::llround(std::max(0.,amount)*100);
    return to_string(v/100)+"."+two(static_cast<unsigned>(v%100));
}
std::string cash(std::int64_t value) {
    // Match the HUD truncation, retaining cents on the detailed page.
    const auto cents=std::abs(value/10000);
    return (value<=-10000 ? "-$" : "$")+to_string(cents/100)+"."+two(static_cast<unsigned>(cents%100));
}
std::string duration(std::uint32_t ticks) {
    const auto seconds=ticks/model::hz;
    return two(seconds/60)+":"+two(seconds%60);
}
}

LoadEstimate load_estimate(const model::Shipment& lot,model::Capacity capacity,LoadStatus state) noexcept {
    LoadEstimate out;
    out.spare={std::max(0.,capacity.kg-lot.kg),std::max(0.,capacity.m3-lot.m3)};
    out.expired=state.elapsed>state.deadline;
    out.lost=sim::cargo_lost(state.integrity);
    if (!out.expired) out.left=state.deadline-state.elapsed;
    out.bonus=!out.lost && !out.expired && state.place==1 && !state.rival_finished;
    const auto payment=sim::forecast(lot,state.integrity,!out.bonus);
    out.base=micro(lot.rate);
    out.maximum=micro(sim::forecast(lot,1,false).gross);
    out.damage=micro(payment.damage);
    // Round the full entry once, including a negative net amount.
    out.net=out.lost ? -out.damage : out.expired ? -micro(lot.full_value) : micro(payment.net());
    return out;
}

std::vector<std::string> load_lines(const sim::DepotCard& card,model::Capacity capacity,const LoadStatus* active) {
    const auto& lot=card.terms.lot;
    auto status=active ? *active : LoadStatus{};
    const auto allowed=static_cast<std::uint32_t>(card.terms.seconds*model::hz);
    if (!active) status.deadline=allowed;
    const auto e=load_estimate(lot,capacity,status);
    const auto limit=lot.limit==model::Limit::mass ? "MASS" : lot.limit==model::Limit::volume ? "VOLUME" : "FIXED";
    const auto route=sim::depot_code(card.post.code)+" > "+sim::depot_code(card.post.target*100);
    const auto mass=card.post.column==model::Body::truck ? decimal(lot.kg/1000)+" T" : decimal(lot.kg)+" KG";
    const auto fragile=std::lround(100*(1-lot.resistance));
    std::vector<std::string> lines{
        route+"   "+card.post.goods.label().substr(0,22),
        "LOAD  "+mass+"    "+decimal(lot.m3)+" M3",
        "FREE  "+decimal(e.spare.kg)+" KG    "+decimal(e.spare.m3)+" M3",
        "QTY   "+decimal(lot.quantity)+"    LIMIT "+limit,
        "FRAGILITY "+to_string(fragile)+"%   TIME "+duration(allowed)+(active ? "   LEFT "+duration(e.left) : ""),
        "BASE  "+cash(e.base)+"    MAX $"+to_string(e.maximum/1000000)
    };
    if (active) {
        lines.push_back("INTACT "+decimal(100*status.integrity)+"%    DAMAGE "+cash(e.damage));
        lines.push_back("PLACE  "+to_string(status.place)+(status.rival_finished ? "    BASE RATE" :
                        e.bonus ? "    FIRST PLACE BONUS" : "    NO BONUS"));
        lines.push_back(std::string(e.lost ? "LOST  " : e.expired ? "LATE  " : "ESTIMATE  ")+cash(e.net));
    }
    return lines;
}
} // namespace reht2::session
