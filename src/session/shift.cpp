#include <reht2/session/shift.hpp>
#include <limits>
#include <algorithm>

namespace reht2::session {
using namespace model;

std::optional<Shift> Shift::begin(Employment game,unsigned slot) {
    // Firms with active employee routes must continue via RoadFleet.
    if (!game.garage_ || game.garage_->owned.slot!=slot || game.competition_ ||
        game.market_ || game.control_ || !game.haulers_.empty() ||
        game.roster_.employees(Employment::player)) return {};
    Shift next(std::move(game));
    if (!next.ready()) return {};
    return next;
}

bool Shift::ready() const noexcept {
    return !active_ && !company_.debt().bankrupt && cash()>=0 && cash()<=40000000000000ll;
}

bool Shift::connects(std::string_view to,std::string_view from) noexcept {
    const auto digits=[](auto s) {
        return s.size()==4 && s.find_first_not_of("0123456789")==s.npos;
    };
    return digits(to) && digits(from) && to.substr(2)=="00" && from.substr(2)!="00" &&
           to.substr(0,2)==from.substr(0,2);
}

bool Shift::same(const Delivery& d) const {
    return d.race() && d.vehicle_use() && d.order().bill && d.order().bill->product &&
           !d.manifest() && !d.train() && d.order().bill->slot==company_.garage()->owned.slot &&
           d.opening_micro()==cash() && company_.consecutive_wins()==d.race()->previous_wins() &&
           (!company_.condition() || company_.condition()==d.initial_condition());
}

bool Shift::open(const Delivery& d) {
    if (!ready() || d.state().phase!=Phase::offered || !same(d)) return false;
    if (!receipts_.empty()) {
        const auto& last=receipts_.back();
        if (last.paid ? !connects(last.to,d.order().from) : last.from!=d.order().from) return false;
    }
    from_=d.order().from;
    to_=d.order().to;
    product_=d.order().bill->cargo;
    seed_=d.order().seed;
    return active_=true;
}

bool Shift::close(const Delivery& d) {
    if (!active_ || !d.finished() || d.events().empty() || !same(d) || from_!=d.order().from ||
        to_!=d.order().to || product_!=d.order().bill->cargo || seed_!=d.order().seed) return false;
    const auto& why=d.events().back().name;
    const auto duration=d.state().tick;
    const auto start=company_.now();
    if (start>std::numeric_limits<std::uint64_t>::max()-duration) return false;
    auto next=company_;
    const auto truck=d.vehicle_use()->condition();
    if (d.success()) {
        if (!next.receive(d)) return false;
    } else {
        // Only economic outcomes are receipts. Engine errors must never
        // change a valid save or pay out a licence.
        if (why!="forfeited" && why!="expired" && why!="lost" && why!="seized" && why!="robbed" && why!="submerged")
            return false;
        next.now_=start+duration;
        next.condition_=truck;
        next.wins_=0;
        if (!next.roster_.receive(Employment::player,cash(),d.balance_micro(),next.now_,0,0) ||
            !next.check_balance()) return false;
    }
    receipts_.push_back({from_,to_,why,duration,cash(),d.transaction_micro(),
                         cash()+d.transaction_micro()-d.balance_micro(),d.balance_micro(),truck,d.place(),d.success()});
    company_=std::move(next);
    active_=false;
    return true;
}
} // namespace reht2::session
