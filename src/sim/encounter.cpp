#include <reht2/sim/encounter.hpp>

#include <algorithm>
#include <bitset>
#include <cmath>
#include <limits>

namespace reht2::sim {
namespace {
bool ordered(const TouchPair& a,const TouchPair& b) {
    return a.a==b.a ? a.b<b.b : a.a<b.a;
}
}

void Contacts::exchange(DriverId a,DriverId b) noexcept {
    const auto swap_id=[&](auto id){return id==a ? b : id==b ? a : id;};
    for (auto& pair:touching) {
        pair.a=swap_id(pair.a);
        pair.b=swap_id(pair.b);
        if (pair.b<pair.a) {
            std::swap(pair.a,pair.b);
            pair.nx=-pair.nx;
            pair.ny=-pair.ny;
        }
    }
    std::sort(touching.begin(),touching.end(),ordered);
}

void Contacts::remove(DriverId id) noexcept {
    touching.erase(std::remove_if(touching.begin(),touching.end(),
        [id](const auto& pair){return pair.a==id || pair.b==id;}),touching.end());
}

void RoadContacts::occupant(unsigned slot,std::uint32_t current) noexcept {
    if (slot>=revision.size() || revision[slot]==current) return;
    mixed.remove(traffic+slot);
    revision[slot]=current;
}

static bool solve(std::vector<MovingTruck>& trucks,Contacts& events,std::uint64_t tick,RoadFrame* frame) {
    constexpr auto capacity=RoadContacts::wall-1;
    const auto bound=frame ? capacity : regular_drivers+1;
    if (!tick || trucks.size()>bound) return false;
    DriverId previous=0;
    for (auto& t:trucks) {
        const auto& m=t.motion;
        if (t.id<=previous || t.id>bound || !(m.mass>0 && m.mass<=1.e7) ||
            !(std::abs(m.speed)<=200 && std::hypot(m.to.x-m.from.x,m.to.y-m.from.y)<=100)) return false;
        for (const auto* p:{&m.from,&m.to})
            if (!(std::abs(p->x)<=1.e6 && std::abs(p->y)<=1.e6 &&
                  std::abs(p->z)<=1.e6 && std::abs(p->yaw)<=4)) return false;
        previous=t.id;
        t.peak={};
        t.street_peak=false;
        t.rear_peak=false;
    }
    std::vector<TouchPair> active,mixed;
    std::bitset<capacity> resolved[capacity]{};
    // Resolve the earliest pair first. Recompute time of contact after each
    // impulse, so a stopped truck cannot also hit a more distant neighbour
    // along the remainder of its original sweep.
    for (;;) {
        std::size_t a=0,b=0;
        Contact first;
        Motion left,right;
        for (std::size_t i=0;i<trucks.size();++i) for (auto j=i+1;j<trucks.size();++j) {
            const auto& x=trucks[i];
            const auto& y=trucks[j];
            // Use the entire swept interval, including a possible
            // correction to the player's position in the main race.
            const auto reach=x.motion.reach()+y.motion.reach();
            const auto distant=[reach](double a0,double a1,double b0,double b1) {
                return std::min(a0,a1)>std::max(b0,b1)+reach || std::min(b0,b1)>std::max(a0,a1)+reach;
            };
            if (distant(x.motion.from.x,x.motion.to.x,y.motion.from.x,y.motion.to.x) ||
                distant(x.motion.from.y,x.motion.to.y,y.motion.from.y,y.motion.to.y)) continue;
            if (resolved[i][j]) continue;
            auto p=x.motion,q=y.motion;
            const auto contact=collide(p,q);
            if (!contact || (first && contact.time>=first.time)) continue;
            a=i; b=j;
            left=p; right=q;
            first=contact;
        }
        if (!first) break;
        auto& x=trucks[a];
        auto& y=trucks[b];
        const auto va=x.motion.speed,vb=y.motion.speed;
        x.motion=left;
        y.motion=right;
        const TouchPair pair{x.id,y.id,first.nx,first.ny};
        resolved[a].set(b);
        const bool extra=y.id>=RoadContacts::racers;
        auto& ledger=extra ? frame->road.mixed : events;
        (extra ? mixed : active).push_back(pair);
        const auto prior=std::lower_bound(ledger.touching.begin(),ledger.touching.end(),pair,ordered);
        const bool sustained=prior!=ledger.touching.end() && prior->a==pair.a && prior->b==pair.b &&
                             prior->nx*pair.nx+prior->ny*pair.ny>.9;
        if (frame) frame->hits.push_back({a,b,first,va,vb,!sustained});
        if (sustained) continue;
        if (frame && (first.rear_a || first.rear_b)) {
            ++frame->road.rears;
            if (first.rear_a && first.rear_b) ++frame->road.both;
        }
        // Player vs grid/flow and grid vs flow have their own race logs.
        if (extra && (x.id==1 || x.id>=RoadContacts::racers)) continue;
        if (ledger.count==std::numeric_limits<std::uint64_t>::max()) return false;
        ++ledger.count;
        ledger.last={tick,x.id,y.id,first,first.impulse/left.mass,first.impulse/right.mass};
        if (extra) {
            if (y.id<RoadContacts::traffic) ++frame->road.racers_hit;
            else ++frame->road.traffic_hit;
        }
        if (first.impulse>x.peak.impulse) { x.peak=first; x.street_peak=extra; x.rear_peak=first.rear_a; }
        if (first.impulse>y.peak.impulse) { y.peak=first; y.rear_peak=first.rear_b; }
    }
    std::sort(active.begin(),active.end(),ordered);
    events.touching=std::move(active);
    if (frame) {
        std::sort(mixed.begin(),mixed.end(),ordered);
        frame->road.mixed.touching=std::move(mixed);
    }
    return true;
}

bool resolve_fleet(std::vector<MovingTruck>& trucks,Contacts& events,std::uint64_t tick) {
    return solve(trucks,events,tick,nullptr);
}

bool resolve_road(RoadFrame& frame) {
    frame.hits.clear();
    return solve(frame.trucks,frame.permanent,frame.tick,&frame);
}
} // namespace reht2::sim
