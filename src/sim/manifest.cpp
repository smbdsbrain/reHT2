#include <reht2/sim/manifest.hpp>
#include <reht2/sim/steering.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace reht2::sim {
using namespace model;

Manifest::Manifest(DepotBoard b,DepotMap m,VehicleSpec v)
    :board_(std::move(b)),map_(std::make_shared<const DepotMap>(std::move(m))),
     empty_(std::move(v)),origin_(board_.now()) {
    for (const auto& site:map_->sites)
        if (site.action==17 && site.has_way && !site.radius && site.code%100==0 &&
            site.code/100<freight_towns) receivers_[site.code/100]=&site;
    for (const auto& pump:map_->pumps)
        if (pump.action==14 && pump.has_way && !pump.radius && pump.code%100==0 &&
            fuel_target(pump.code/100)) receivers_[pump.code/100]=&pump;
}

std::optional<Manifest> Manifest::start(DepotBoard b,DepotMap m,VehicleSpec v,Location start) {
    if (b.cargo().size()!=1 || b.vehicle_!=v.slot) return {};
    const auto& c=b.cargo().front();
    const auto* site=depot_at(m,start);
    const auto q=depot_quote(m,v,c.post);
    if (!site || !site->has_way || site->action!=17 || site->code!=c.post.code ||
        !q || c.accepted!=b.now() || q->seconds!=c.terms.seconds ||
        q->lot.quantity!=c.terms.lot.quantity || q->lot.rate!=c.terms.lot.rate) return {};
    Manifest book(std::move(b),std::move(m),std::move(v));
    if (!book.receiver(book.cargo().front().post.target)) return {};
    return book;
}

Manifest::Tick Manifest::deadline(const DepotCard& c) const noexcept {
    const auto limit=std::uint64_t{std::numeric_limits<Tick>::max()};
    return static_cast<Tick>(std::min(limit,c.accepted-origin_+static_cast<std::uint64_t>(c.terms.seconds*hz)));
}

Capacity Manifest::load() const noexcept {
    Capacity total;
    for (const auto& c:cargo()) {
        total.kg+=c.terms.lot.kg;
        total.m3+=c.terms.lot.m3;
    }
    return total;
}

std::uint32_t Manifest::kilograms() const noexcept {
    return static_cast<std::uint32_t>(std::round(load().kg));
}
std::uint32_t Manifest::received() const noexcept {
    return static_cast<std::uint32_t>(std::round(received_));
}

Settlement Manifest::outstanding(bool behind) const noexcept {
    Settlement total;
    for (const auto& c:cargo()) {
        const auto money=forecast(c.terms.lot,c.integrity,behind);
        total.gross+=money.gross;
        total.damage+=money.damage;
    }
    return total;
}

bool Manifest::wait_for_tractor(Tick tick) {
    if (cargo().size()!=1 || !receipts_.empty() || cargo()[0].accepted!=board_.now() ||
        !board_.advance(origin_+tick)) return false;
    board_.cargo_.front().accepted=board_.now();
    return true;
}

bool Manifest::advance(Tick tick,bool unattended) {
    if (!board_.advance(origin_+tick)) return false;
    // A skip across multiple deadlines must produce the same receipts
    // and rounding as single ticks, including ties at a common deadline.
    while (!cargo().empty()) {
        auto due=tick;
        for (const auto& c:cargo()) due=std::min(due,deadline(c));
        if (due==tick) break;
        close(unattended ? Outcome::abandoned : Outcome::expired,0,false,due+1);
    }
    return true;
}

DepotResult Manifest::pickup(Location p,std::optional<std::uint64_t> ticket) {
    const auto* gate=depot_at(*map_,p);
    if (!gate || !gate->has_way || gate->action!=17 || gate->code%100==0) return DepotResult::wrong_gate;
    const auto* row=board_.lookup(gate->code,empty_.body);
    if (!row) return DepotResult::missing;
    // Ordinary maps need no pump graph. Let the board report a wrong
    // body or stale offer before asking for a receiver of that load type.
    if (row->goods.fuel==(empty_.attached==TrailerBody::tanker) && !receiver(row->target))
        return DepotResult::unreachable;
    return board_.take(*map_,empty_,gate->code,ticket.value_or(row->ticket)).result;
}

bool Manifest::impact(double strength) {
    bool changed=false,lost=false;
    for (auto& c:board_.cargo_) {
        const auto next=after_impact(c.integrity,c.terms.lot.resistance,strength);
        changed|=next!=c.integrity;
        c.integrity=next;
        lost|=cargo_lost(next);
    }
    if (lost) close(Outcome::lost);
    return changed;
}

unsigned Manifest::receive(const TruckPose& a,const TruckPose& b,bool behind) {
    unsigned count=0;
    for (std::size_t i=0;i<cargo().size();) {
        const auto town=cargo()[i].post.target;
        const auto* site=receiver(town);
        bool reached=site && crosses(site->area,a,b);
        if (!reached && site && fuel_target(town)) {
            for (const auto& second:map_->pumps) {
                if (&second!=site && second.action==14 && second.code==site->code &&
                    crosses(second.area,a,b)) { reached=true; break; }
            }
        }
        if (reached) count+=close(Outcome::delivered,town,behind);
        else ++i;
    }
    if (count) board_.loaded_=board_.now();
    return count;
}

unsigned Manifest::confiscate() { return close(Outcome::seized); }

unsigned Manifest::surrender() { return close(Outcome::robbed); }

unsigned Manifest::cancel() { return close(Outcome::forfeited); }

unsigned Manifest::close(Outcome reason,unsigned town,bool behind,Tick at) {
    if (!at) at=now();
    auto& open=board_.cargo_;
    const auto matches=[&](const DepotCard& c) {
        switch (reason) {
        case Outcome::delivered: return c.post.target==town;
        case Outcome::abandoned:
        case Outcome::expired: return at>deadline(c);
        case Outcome::lost: return cargo_lost(c.integrity);
        case Outcome::seized: return c.post.goods.disguised();
        case Outcome::robbed:
        case Outcome::forfeited: return true;
        }
        return false;
    };
    const auto prior=open.size();
    double sum=0;
    std::int64_t entered=0;
    for (const auto& c:open) if (matches(c)) {
        const auto& lot=c.terms.lot;
        auto payment=forecast(lot,c.integrity,behind);
        if (reason==Outcome::delivered) received_+=lot.kg;
        else {
            payment.gross=0;
            if (reason==Outcome::abandoned || reason==Outcome::seized || reason==Outcome::robbed) payment.damage=0;
            else if (reason!=Outcome::lost) payment.damage=lot.full_value;
        }
        // One account entry per operation. Allocate its rounding remainder
        // to the current line so the sum of receipts is exactly reproducible.
        sum+=payment.net();
        settled_.gross+=payment.gross;
        settled_.damage+=payment.damage;
        const auto amount=std::llround(sum*1e6);
        receipts_.push_back({c,reason,at,reason==Outcome::delivered && !behind,amount-entered});
        entered=amount;
    }
    posted_+=entered;
    open.erase(std::remove_if(open.begin(),open.end(),matches),open.end());
    return static_cast<unsigned>(prior-open.size());
}

} // namespace reht2::sim
