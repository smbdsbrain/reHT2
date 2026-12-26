#include <reht2/session/freight_world.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/depot.hpp>
#include <reht2/sim/trip.hpp>
#include <reht2/sim/roam.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
// A connector is the distance from the trigger to the drive aisle. Point
// down the exit, since the connector itself can be shorter than a wheelbase.
double bearing(const model::Itinerary& r,const model::Location& a) {
    const auto& b=r.marks[1].xyz;
    const auto aim=r.legs.front().joint && r.legs.front().end_mm<=10000 ?
        sim::locate(r,r.legs.front().end_mm+10000) : b;
    return std::atan2(aim[1]-a[1],aim[0]-a[0]);
}
}
double pickup_heading(const model::Itinerary& r) {
    return r.marks.size()<2 || r.legs.empty() ? 0 : bearing(r,r.marks.front().xyz);
}

bool place_at_depot(model::Itinerary& r,const model::DepotMap& map,const model::VehicleSpec& v,
                    const model::Passage& road) {
    if (!road.world || road.world->cells.empty() || r.legs.empty() || r.marks.size()<2 ||
        road.world->cells.front().name!=r.legs.front().room || r.marks[0].mm ||
        !r.marks[1].mm || r.marks[1].mm>r.legs.front().end_mm) return false;
    const auto a=r.marks[0].xyz,b=r.marks[1].xyz;
    const auto yaw=pickup_heading(r);
    const auto* gate=sim::depot_at(map,a);
    if (!gate || gate->action!=17 || !gate->has_way || sim::depot_code(gate->code)!=r.from) return false;
    const auto trim=[&](model::Location at,unsigned mm) {
        if (r.length()<100000+mm) return false;
        r.marks.front().xyz=at;
        for (std::size_t k=1;k<r.marks.size();++k) r.marks[k].mm-=mm;
        for (auto& leg:r.legs) leg.end_mm-=mm;
        if (r.metres) r.metres-=mm*.001;
        return true;
    };
    // Some B3D trigger centres overlap a building. Search the initial
    // driveway only, stopping at its edge or the first different bay.
    for (unsigned mm=0;mm<r.marks[1].mm && mm<=10000;mm+=250) {
        const auto t=double(mm)/r.marks[1].mm;
        auto at=a;
        for (unsigned i=0;i<3;++i) at[i]+=(b[i]-a[i])*t;
        if (sim::depot_at(map,at)!=gate) break;
        const auto state=sim::spawn(v,road,{at[0],at[1],at[2],bearing(r,at)});
        if (!state || state->contacts!=4) continue;
        return trim(at,mm);
    }
    // At an end bay a diagonal driveway can straddle the edge of a slab.
    // Retry along the local long axis of this same loading rectangle.
    if (r.legs[0].joint && r.legs[0].end_mm==r.marks[1].mm && r.marks[1].mm<=10000) {
        const auto first=r.marks[1].mm;
        for (double offset=.5;offset<=3.;offset+=.5) for (double sign:{-1.,1.}) {
            for (unsigned mm=250;mm<first;mm+=250) {
                auto at=a;
                for (unsigned i=0;i<3;++i) at[i]+=(b[i]-a[i])*double(mm)/first;
                at[0]+=sign*offset*gate->area.c;
                at[1]+=sign*offset*gate->area.s;
                if (sim::depot_at(map,at)!=gate) continue;
                const auto state=sim::spawn(v,road,{at[0],at[1],at[2],bearing(r,at)});
                if (!state || state->contacts!=4) continue;
                const auto span=std::lround(1000*std::hypot(b[0]-at[0],b[1]-at[1],b[2]-at[2]));
                if (span<=0 || span>=long(first)) continue;
                const auto saved=first-static_cast<unsigned>(span);
                if (trim(at,saved)) return true;
            }
        }
    }
    // A row of loading bays may run along the face of a building. If the
    // centre line is blocked, try the parallel aisle on the same level.
    const auto flags=r.marks[1].flags;
    if ((flags!=6 && flags!=10) || r.marks[1].width_m<6.) return false;
    const auto width=std::min(r.marks[1].width_m*.5-1.25,4.5);
    const auto c=std::cos(yaw),s=std::sin(yaw);
    std::size_t end=1;
    while (end+1<r.marks.size() && r.marks[end+1].flags==flags) {
        const auto& p=r.marks[end+1].xyz;
        if (std::abs((p[0]-a[0])*s-(p[1]-a[1])*c)>.1) break;
        ++end;
    }
    for (double offset=1.5;offset<=width;offset+=.25) for (double sign:{-1.,1.}) {
        const auto dx=-sign*s*offset,dy=sign*c*offset;
        auto at=a;
        at[0]+=dx; at[1]+=dy;
        if (sim::depot_at(map,at)!=gate) continue;
        const auto state=sim::spawn(v,road,{at[0],at[1],at[2],yaw});
        if (!state || state->contacts!=4 || std::abs(state->roll)>.1) continue;
        // Test the whole straight exit, including the rear of the truck.
        const auto& exit=r.marks[end].xyz;
        auto future=*state;
        const double reach=std::min(100.,std::hypot(exit[0]-a[0],exit[1]-a[1]));
        bool clear=true;
        for (double along=0;along<reach;along+=2.) {
            const auto prior=future;
            future.x=at[0]+c*std::min(reach,along+2.);
            future.y=at[1]+s*std::min(reach,along+2.);
            if (sim::contact(*road.world,prior,future,false)) { clear=false; break; }
        }
        if (!clear) continue;
        // The parallel line has the same longitudinal stations. Keep the
        // final receiving point fixed even on a single straight driveway.
        for (std::size_t i=0;i<=end && i+1<r.marks.size();++i) {
            r.marks[i].xyz[0]+=dx;
            r.marks[i].xyz[1]+=dy;
        }
        return true;
    }
    return false;
}

std::optional<model::Trail> freight_trail(const model::Itinerary& r,bool follow_lane) {
    if (!r.receiver || r.legs.empty() || r.marks.size()<2 || r.length()<100000 ||
        r.length()>100000000 || r.marks.front().mm || r.legs.back().end_mm!=r.length()) return {};
    std::uint32_t prev=0;
    for (const auto& leg:r.legs) {
        if (leg.room.empty() || leg.end_mm<=prev) return {};
        prev=leg.end_mm;
    }
    for (std::size_t i=0;i<r.marks.size();++i) {
        if (i && r.marks[i].mm<=r.marks[i-1].mm) return {};
        for (auto v:r.marks[i].xyz) if (!(std::abs(v)<1e6)) return {};
    }
    model::Trail t;
    t.from=r.legs.front().room;
    t.to=r.legs.back().room;
    t.length=r.length()*.001;
    t.path.reserve(r.length()/2000+2);
    // On divided roads the WAY curve runs near the median. Ease into the
    // carriageway before the front axle reaches the gap between the decks.
    std::vector<double> lane;
    lane.reserve(t.path.capacity());
    auto mark=r.marks.begin()+1;
    for (std::uint32_t mm=0;;mm=std::min(mm+2000,r.length())) {
        while (mark->mm<mm) ++mark;
        const double offset=follow_lane && (mark->flags==5 || mark->flags==9) && mark->width_m>=8. ?
            std::min(mark->width_m*.25,6.) : 0.;
        lane.push_back(std::min({offset,mm*.00012,(r.length()-mm)*.00012}));
        const auto p=sim::locate(r,mm);
        t.path.push_back({p[0],p[1],p[2]});
        if (mm==r.length()) break;
    }
    // A portal connector has no cross section of its own.
    for (std::size_t i=1;i+1<lane.size();++i)
        if (!lane[i] && lane[i-1] && lane[i+1]) lane[i]=std::min(lane[i-1],lane[i+1]);
    for (std::size_t i=1;i<lane.size();++i) lane[i]=std::min(lane[i],lane[i-1]+.28);
    for (auto i=lane.size()-1;i>0;--i) lane[i-1]=std::min(lane[i-1],lane[i]+.28);
    for (std::size_t i=1;i+1<lane.size();++i) if (lane[i]>0) {
        const auto mm=static_cast<std::uint32_t>(2000*i);
        const auto lo=sim::locate(r,mm>4000 ? mm-4000 : 0),hi=sim::locate(r,mm+4000);
        const double x=hi[0]-lo[0],y=hi[1]-lo[1],len=std::hypot(x,y);
        if (len<.01) continue;
        t.path[i].x+=lane[i]*y/len;
        t.path[i].y-=lane[i]*x/len;
    }
    const auto& a=r.marks[0].xyz;
    t.start={a[0],a[1],a[2],pickup_heading(r)};
    return t;
}
} // namespace reht2::session
