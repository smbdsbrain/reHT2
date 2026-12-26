#include <reht2/session/detail/haulage_save.hpp>

#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace reht2::session::detail {
using namespace sim;
namespace {
void real64(Writer& w,double x) {
    std::uint64_t raw;
    static_assert(sizeof(double)==sizeof(raw) && std::numeric_limits<double>::is_iec559);
    std::memcpy(&raw,&x,sizeof(raw));
    w.u64(raw);
}
bool valid(const Cab& cab) {
    if (cab.gear>=15 || !(std::abs(cab.speed)<=200)) return false;
    if (!cab.parked) return !cab.speed;
    const auto& p=*cab.parked;
    return std::abs(p.x)<=1.e6 && std::abs(p.y)<=1.e6 && std::abs(p.z)<=1.e6 &&
           std::abs(p.yaw)<=4 && std::abs(p.wheel)<=.6 && std::abs(p.yaw_rate)<=2;
}
void write(Writer& w,const Cab& cab) {
    w.u32(cab.gear);
    real64(w,cab.speed);
    w.u32(cab.parked ? 1u : 0u);
    if (cab.parked) {
        const auto& p=*cab.parked;
        for (auto v:{p.x,p.y,p.z,p.yaw,p.wheel,p.yaw_rate}) real64(w,v);
    }
}
bool read(base::Reader& r,Cab& cab) {
    if (r.remaining()<16) return false;
    cab.gear=*r.u32_le();
    cab.speed=*r.f64_le();
    const auto parked=*r.u32_le();
    if (parked>1 || (parked && r.remaining()<48)) return false;
    if (parked) cab.parked=model::TruckPose{*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le()};
    return valid(cab);
}
void write(Writer& w,const Condition& c) {
    w.u32(c.slot); w.u32(c.equipment.flags()); w.u32(c.equipment.extras);
    w.u32(c.fuel_ppb); w.u32(c.tyres_ppb); w.u32(c.brakes_ppb); w.u32(c.heat_ppb); w.u64(c.odometer_mm);
    for (auto v:c.damage_ppb) w.u32(v);
    w.u32(c.engine_ppb); w.u32(c.charges_used); w.u32(static_cast<unsigned>(c.fire)); w.u32(c.fire_ticks);
}
bool read(base::Reader& r,Condition& c) {
    if (r.remaining()<72) return false;
    c.slot=*r.u32_le();
    const auto flags=*r.u32_le();
    c.equipment={(flags&1)!=0,(flags&2)!=0,(flags&4)!=0,(flags&8)!=0,*r.u32_le()};
    c.fuel_ppb=*r.u32_le(); c.tyres_ppb=*r.u32_le(); c.brakes_ppb=*r.u32_le(); c.heat_ppb=*r.u32_le();
    c.odometer_mm=*r.u64_le();
    for (auto& v:c.damage_ppb) v=*r.u32_le();
    c.engine_ppb=*r.u32_le(); c.charges_used=*r.u32_le();
    c.fire=static_cast<model::Fire>(*r.u32_le()); c.fire_ticks=*r.u32_le();
    return flags==c.equipment.flags() && c.valid();
}
}

namespace {
constexpr unsigned pair_limit=regular_drivers*(regular_drivers+1)/2;
bool unit(double x,double y) { return std::abs(x*x+y*y-1.)<1.e-6; }

bool valid(const Contacts& events,const Competition& rivals,std::uint64_t now) {
    const auto& last=events.last;
    const auto& h=last.hit;
    if (!events.count || events.count>std::numeric_limits<std::uint64_t>::max()/2 ||
        (events.count-1)/pair_limit>=now || events.lost>events.count*2 ||
        !last.tick || last.tick>now || !last.a || last.a>=last.b ||
        (last.a!=1 && !rivals.firms.find(last.a)) || !rivals.firms.find(last.b) ||
        !(h.time>=0 && h.time<=1 && unit(h.nx,h.ny) && h.impulse>0 && h.impulse<=4.e9 &&
          std::abs(h.x)<=1.01e6 && std::abs(h.y)<=1.01e6 &&
          last.first>0 && last.first<=400 && last.second>0 && last.second<=400) ||
        events.touching.size()>pair_limit || events.touching.size()>events.count) return false;
    std::pair<DriverId,DriverId> prior{};
    for (const auto& pair:events.touching) {
        const auto key=std::make_pair(pair.a,pair.b);
        if (key<=prior || !pair.a || pair.a>=pair.b || !rivals.firms.find(pair.b) ||
            !unit(pair.nx,pair.ny)) return false;
        prior=key;
    }
    return true;
}

void write(Writer& w,const Contacts& events) {
    const auto& last=events.last;
    const auto& h=last.hit;
    w.u64(events.count); w.u64(events.lost); w.u64(last.tick); w.u32(last.a); w.u32(last.b);
    for (auto v:{h.time,h.nx,h.ny,h.impulse,h.x,h.y,last.first,last.second}) real64(w,v);
    w.u32(static_cast<unsigned>(events.touching.size()));
    for (const auto& p:events.touching) {
        w.u32(p.a); w.u32(p.b); real64(w,p.nx); real64(w,p.ny);
    }
}

bool read(base::Reader& r,Contacts& events) {
    if (r.remaining()<100) return false;
    events.count=*r.u64_le(); events.lost=*r.u64_le();
    auto& last=events.last;
    last.tick=*r.u64_le(); last.a=*r.u32_le(); last.b=*r.u32_le();
    last.hit={*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le(),*r.f64_le()};
    last.first=*r.f64_le(); last.second=*r.f64_le();
    const auto count=*r.u32_le();
    if (count>pair_limit || r.remaining()!=count*24) return false;
    for (unsigned i=0;i<count;++i)
        events.touching.push_back({*r.u32_le(),*r.u32_le(),*r.f64_le(),*r.f64_le()});
    return true;
}
} // namespace

// RHTC 12 keeps the original competition index intact. Entries below
// explicitly bind changes to a world ID and personnel account.
bool write_cabs(Writer& w,const Control& c,const Competition& rivals,std::uint64_t now,const Contacts& contacts) {
    if (!valid(c.human) || c.crew.size()>regular_drivers || c.equipment<0 || c.cargo<0 ||
        (c.order && c.human.parked)) return false;
    w.u64(static_cast<std::uint64_t>(c.equipment));
    w.u64(static_cast<std::uint64_t>(c.cargo));
    write(w,c.human);
    w.u32(c.order ? 1u : 0u);
    if (c.order && !write_job(w,*c.order,now)) return false;
    w.u32(static_cast<unsigned>(c.crew.size()));
    for (const auto& pair:c.crew) {
        const auto& a=pair.second;
        const auto* actor=rivals.firms.find(pair.first);
        if (!actor || !valid(a.cab) || (a.condition && !a.condition->valid())) return false;
        w.u32(pair.first); w.u32(a.account); w.u32(actor->terms.vehicle.id);
        write(w,a.cab);
        w.u32(a.condition ? 1u : 0u);
        if (a.condition) write(w,*a.condition);
    }
    if (contacts.count) {
        if (!valid(contacts,rivals,now)) return false;
        write(w,contacts);
    }
    return true;
}

bool read_cabs(base::Reader r,Control& c,Competition& rivals,const Companies& roster,
               const Market::Fleet& fleet,std::uint64_t now,Contacts* contacts) {
    if (r.remaining()<40) return false;
    const auto tools=*r.u64_le(),security=*r.u64_le();
    constexpr auto max=static_cast<std::uint64_t>(std::numeric_limits<Money>::max());
    if (tools>max || security>max-tools) return false;
    c.equipment=static_cast<Money>(tools);
    c.cargo=static_cast<Money>(security);
    if (!read(r,c.human) || r.remaining()<8) return false;
    const auto active=*r.u32_le();
    if (active>1 || (active && (c.human.parked || !read_job(r,c.order.emplace(),now))) ||
        r.remaining()<4) return false;
    const auto count=*r.u32_le();
    if (count>regular_drivers) return false;
    auto firms=rivals.firms.accounts();
    std::set<DriverId> linked;
    DriverId last=1;
    for (unsigned i=0;i<count;++i) {
        if (r.remaining()<32) return false;
        const auto id=*r.u32_le(),account=*r.u32_le(),variant=*r.u32_le();
        const auto* employee=roster.find(account);
        if (id<=last || !firms.count(id) || account<=1 || !employee || !linked.insert(account).second ||
            variant>=fleet.size() || fleet[variant].id!=variant || !model::driveable(fleet[variant]) ||
            employee->terms.vehicle.id!=variant ||
            (employee->employer && (firms.at(id).logo || firms.at(id).employer))) return false;
        auto& a=c.crew[id];
        last=id;
        a.account=account;
        auto& car=firms.at(id).terms.vehicle;
        a.original=car.id;
        car=fleet[variant];
        if (!read(r,a.cab) || r.remaining()<4) return false;
        const auto state=*r.u32_le();
        if (state>1 || (state && (!read(r,a.condition.emplace()) || a.condition->slot!=car.slot))) return false;
    }
    if (contacts && (!read(r,*contacts) || !valid(*contacts,rivals,now))) return false;
    return !r.remaining() && rivals.firms.restore_competition(std::move(firms));
}
} // namespace reht2::session::detail
