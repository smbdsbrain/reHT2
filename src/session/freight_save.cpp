#include <reht2/session/freight_save.hpp>
#include <reht2/session/weather_save.hpp>
#include <reht2/session/detail/record.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace reht2::session {
using namespace model;
namespace {
constexpr auto max_ticks=hz*max_seconds;
constexpr std::uint32_t magic=0x4a544852; // RHTJ
constexpr std::uint32_t train_magic=0x54544852; // RHTT
bool same(const PlayerCommand& c,DepotAction a,DriveKey p,Turn t) {
    return c.action==a && c.pedal==p && c.turn==t;
}
bool start_key(DepotAction a) {
    return a==DepotAction::load || a==DepotAction::hitch || a==DepotAction::reverse || a==DepotAction::parking;
}
bool valid(const PlayerCommand& c) {
    return c.ticks>0 && c.ticks<=max_ticks && c.turn>=Turn::centre && c.turn<=Turn::right &&
        c.pedal>=DriveKey::release && c.pedal<=DriveKey::down &&
        (c.action==DepotAction::none || (start_key(c.action) && c.pedal==DriveKey::release && c.turn==Turn::centre));
}
std::uint32_t stamp(const Delivery& run) {
    detail::Writer w;
    const auto& s=run.state();
    const auto& m=*run.manifest();
    const auto& market=m.board();
    auto number=[&](double v,double scale=1e6) {
        w.u64(static_cast<std::uint64_t>(std::llround(v*scale)));
    };
    w.u64(run.route().dataset);
    w.u64(run.route().edition);
    w.u64(market.profile());
    if (run.weather()) {
        const auto sky=save_weather(*run.weather(),run.route().edition);
        w.bytes.insert(w.bytes.end(),sky.begin(),sky.end());
    }
    if (run.race() && run.race()->previous_wins()) {
        w.u32(0x534e4957); // W I N S
        w.u32(run.race()->previous_wins());
    }
    if (run.reversing()) w.u32(0x58564552);
    if (run.parking_brake()) w.u32(0x4b524150);
    if (run.train()) {
        const auto& t=*run.train();
        w.u32(0x48435448); // H T C H
        w.u32(t.trailer().slot);
        w.u32(run.roadside());
        w.u32(run.waiting_for_tractor());
        w.u32(t.owner());
        w.u32(t.released().value_or(0));
        w.u32(t.contacts());
        w.u32(static_cast<unsigned>(t.last()));
        for (auto v:{t.pose().x,t.pose().y,t.pose().z,t.pose().yaw,t.pose().yaw_rate,
                     t.angle(),t.speed(),t.link().axle,t.link().pin.forward,t.link().saddle.forward})
            number(v);
        const auto& f=t.fire();
        if (f.lit || f.spent) {
            w.u32(f.start); w.u32(f.flashes); w.u32(f.kicks); w.u32(f.cluster); w.u32(f.spent);
            for (auto tick:f.at) w.u32(tick);
        }
    }
    w.u32(market.progress());
    w.u32(run.order().seed);
    w.u32(m.vehicle().slot);
    w.string(run.order().from);
    w.string(run.order().to);
    w.string(run.order().closed);
    w.string(run.driver_route().to);
    w.u32(run.driver_route().length());
    w.u32(s.tick);
    w.u32(static_cast<unsigned>(s.phase));
    w.u32(s.received);
    w.u32(s.cargo);
    w.u64(static_cast<std::uint64_t>(run.balance_micro()));
    w.u64(static_cast<std::uint64_t>(run.transaction_micro()));
    w.u32(run.ahead());
    w.u32(run.place());
    w.u32(run.progress());
    w.u32(run.navigating());
    w.u32(run.speed_checks().has_value());
    w.u32(run.wheels().has_value());
    for (double v:{s.drive.speed_m_s,s.drive.position_m,s.drive.rpm,s.cab.x,s.cab.y,s.cab.z,
                   s.cab.yaw,s.cab.wheel,s.cab.yaw_rate,run.mass_kg()}) number(v);
    w.u32(s.drive.gear);
    w.u64(market.now());
    w.u32(market.revisions());
    for (const auto& p:market.postings()) {
        w.u64(p ? p->ticket : 0);
        if (!p) continue;
        w.u64(p->due);
        w.u32(p->goods.id);
        w.u32(p->goods.declared_id);
        w.u32(p->target);
    }
    const auto card=[&](const sim::DepotCard& c) {
        w.u64(c.post.ticket);
        w.u64(c.accepted);
        w.u32(c.post.goods.id);
        w.u32(c.post.target);
        w.u32(m.deadline(c));
        number(c.terms.lot.kg);
        number(c.terms.lot.m3);
        number(c.terms.lot.rate);
        number(c.integrity,1e9);
    };
    w.u32(static_cast<unsigned>(m.cargo().size()));
    for (const auto& c:m.cargo()) card(c);
    w.u32(static_cast<unsigned>(m.receipts().size()));
    for (const auto& r:m.receipts()) {
        card(r.card);
        w.u32(static_cast<unsigned>(r.outcome));
        w.u32(r.tick);
        w.u32(r.premium);
        w.u64(static_cast<std::uint64_t>(r.amount_micro));
    }
    if (const auto& u=run.vehicle_use()) {
        w.u32(run.devices().installed);
        number(u->fuel()); number(u->tyres()); number(u->brakes()); number(u->distance_m(),1000.);
    }
    w.u32(run.race().has_value());
    if (const auto& race=run.race()) {
        w.u32(race->tick());
        w.u32(race->field());
        w.u32(race->collisions());
        for (const auto& r:race->drivers()) {
            w.u32(r.vehicle.slot);
            if (r.variant) { w.u32(0x44495645); w.u32(*r.variant); }
            if (r.carrier) { w.u32(0x56495244); w.u32(r.carrier); }
            w.u32(r.start); w.u32(r.finish); w.u32(r.retired);
            number(r.drive.position_m); number(r.drive.speed_m_s);
            number(r.cab.x); number(r.cab.y); number(r.integrity,1e9);
        }
    }
    return detail::checksum({w.bytes.data(),w.bytes.size()});
}
}

std::optional<FreightJournal> FreightJournal::begin(const Delivery& d) {
    if (!d.manifest() || d.state().tick || d.state().phase!=Phase::offered) return {};
    FreightJournal f;
    f.train_=d.train().has_value();
    f.start_=stamp(d);
    return f;
}

bool FreightJournal::starts(const Delivery& d) const {
    if (!d.manifest() || d.state().phase!=Phase::offered || d.state().tick || stamp(d)!=start_) return false;
    if (d.train().has_value()!=train_) return false;
    if (runs_.empty()) return true;
    if (d.roadside() ? runs_.front().action==DepotAction::load : runs_.front().action!=DepotAction::load)
        return false;
    if (!d.train()) for (const auto& c:runs_) if (c.action==DepotAction::hitch) return false;
    return true;
}

bool FreightJournal::matches(const Delivery& d) const {
    return d.manifest() && d.state().phase==Phase::driving && d.state().tick==ticks_ && stamp(d)==finish_;
}

bool FreightJournal::append(DepotAction action,DriveKey pedal,Turn turn) {
    if (ticks_>=max_ticks || (!train_ && (action==DepotAction::hitch || (!ticks_ && action!=DepotAction::load))) || !valid({1,action,pedal,turn})) return false;
    if (!runs_.empty() && same(runs_.back(),action,pedal,turn)) ++runs_.back().ticks;
    else runs_.push_back({1,action,pedal,turn});
    ++ticks_;
    return true;
}

std::vector<std::uint8_t> FreightJournal::save(const Delivery& d) const {
    if (!d.manifest() || !ticks_ || d.state().tick!=ticks_ || d.state().phase!=Phase::driving) return {};
    detail::Writer w;
    // Preserve the original byte layout for commands that v1 can play.
    const auto parking=std::any_of(runs_.begin(),runs_.end(),[](const auto& c){return c.action==DepotAction::parking;});
    w.u32(train_ ? train_magic : magic); w.u32(parking ? 2 : 1); w.u32(hz);
    w.u32(start_); w.u32(stamp(d)); w.u32(ticks_); w.u32(static_cast<unsigned>(runs_.size()));
    for (const auto& c:runs_) {
        const auto action=c.action==DepotAction::parking ? 2u<<26 :
                          c.action==DepotAction::reverse ? 1u<<26 : static_cast<unsigned>(c.action)<<20;
        w.u32(c.ticks | action |
            (static_cast<unsigned>(c.pedal)<<22) | (static_cast<unsigned>(c.turn)<<24));
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}

std::optional<FreightJournal> FreightJournal::read(base::ByteView bytes) {
    if (!bytes.data || bytes.size<36 || bytes.size>limit) return {};
    base::Reader r(bytes);
    const auto tag=r.u32_le();
    const auto version=*r.u32_le();
    if ((tag!=magic && tag!=train_magic) || (version!=1 && version!=2) || r.u32_le()!=hz) return {};
    bool parking=false;
    FreightJournal f;
    f.train_=tag==train_magic;
    f.start_=*r.u32_le();
    f.finish_=*r.u32_le();
    const auto ticks=*r.u32_le(),n=*r.u32_le();
    if (!n || n>ticks || ticks>max_ticks || bytes.size!=32+4*n) return {};
    base::Reader tail({bytes.data+bytes.size-4,4});
    if (tail.u32_le()!=detail::checksum({bytes.data,bytes.size-4})) return {};
    for (unsigned i=0;i<n;++i) {
        const auto v=*r.u32_le();
        const auto special=v>>26;
        if (special>version || (special && (v&(3u<<20)))) return {};
        if (special==2) parking=true;
        const auto action=special==2 ? DepotAction::parking : special==1 ? DepotAction::reverse :
                          static_cast<DepotAction>((v>>20)&3u);
        PlayerCommand c{v&0xfffffu,action,
                         static_cast<DriveKey>((v>>22)&3u),static_cast<Turn>((v>>24)&3u)};
        if (!valid(c) || c.ticks>ticks-f.ticks_ || (!f.train_ && (c.action==DepotAction::hitch || (!i && c.action!=DepotAction::load))) ||
            (i && same(f.runs_.back(),c.action,c.pedal,c.turn))) return {};
        f.ticks_+=c.ticks;
        f.runs_.push_back(c);
    }
    if (f.ticks_!=ticks || parking!=(version==2)) return {};
    return f;
}

bool valid_freight_save(base::ByteView bytes) { return FreightJournal::read(bytes).has_value(); }
} // namespace reht2::session
