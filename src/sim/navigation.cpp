#include <reht2/sim/navigation.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
double squared(const Location& a,const Location& b) noexcept {
    const auto x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z;
}

struct Acquisition {
    RoadLink::Hop hop;
    Location point;
    double along;
};

std::optional<Guidance> project_road(const RoadField& field,const Location& p,
                                     Acquisition* entry=nullptr,double yaw=0,bool cargo=false) noexcept {
    const auto radius=cargo ? 1500. : entry ? 50. : field.radius;
    const auto x=entry ? std::cos(yaw) : 0.;
    const auto y=entry ? std::sin(yaw) : 0.;
    double best=radius*radius;
    const auto direct=std::sqrt(squared(field.goal,p));
    if (!(direct<=1e7)) return {};
    std::optional<Guidance> result;
    const auto test=[&](std::size_t id) {
        const auto& road=field.links[id];
        if (road.marks.size()<2 || !(road.low[0]<=road.high[0] && road.low[1]<=road.high[1] &&
                                  road.low[2]<=road.high[2])) return;
        const Location box{std::clamp(p[0],road.low[0],road.high[0]),
                           std::clamp(p[1],road.low[1],road.high[1]),
                           std::clamp(p[2],road.low[2],road.high[2])};
        if (squared(p,box)>best) return;
        for (std::size_t i=1;i<road.marks.size();++i) {
            const auto& a=road.marks[i-1];
            const auto& b=road.marks[i];
            const auto length2=squared(a.xyz,b.xyz);
            if (!(length2>0)) continue;
            double dot=0;
            for (unsigned j=0;j<3;++j) dot+=(p[j]-a.xyz[j])*(b.xyz[j]-a.xyz[j]);
            const auto t=std::clamp(dot/length2,0.,1.);
            Location q{};
            for (unsigned j=0;j<3;++j) q[j]=a.xyz[j]+t*(b.xyz[j]-a.xyz[j]);
            const auto error=squared(p,q);
            if (!(error<=best)) continue;
            if (entry && !cargo) {
                // A returning cab can be beyond the shoulder. Keep grade
                // separation and exclude one-way spans opposing its heading.
                // A two-way road remains available from either heading.
                if (std::abs(p[2]-q[2])>4.) continue;
                const auto forward=x*(b.xyz[0]-a.xyz[0])+y*(b.xyz[1]-a.xyz[1]);
                if ((forward<0 && road.front.factor>=10000.) ||
                    (forward>=0 && road.back.factor>=10000.)) continue;
            }
            // Do not jump to a different connected road across a gap.
            // At a shared vertex either direction may be the cheaper one.
            if (error<best) result.reset();
            best=error;
            const auto along=a.metres+t*(b.metres-a.metres);
            const auto consider=[&](const RoadLink::Exit& leg,const Location& end,double approach,bool forward) {
                if (leg.remaining<0 || (entry && leg.factor>=10000.)) return;
                const auto cost=leg.remaining+approach*leg.factor;
                if (!(cost>=0 && cost<=1e12)) return;
                const auto mm=std::llround(cost*1000);
                if (result && result->cost_mm<=mm) return;
                if (entry) *entry={{id,forward},q,along};
                const auto near=direct<=100.;
                result=Guidance{mm,near ? std::llround(direct*1000) : mm,
                                std::llround(std::sqrt(error)*1000),near,end,leg.next};
            };
            consider(road.front,road.marks.front().xyz,along,false);
            consider(road.back,road.marks.back().xyz,road.marks.back().metres-along,true);
        }
    };
    if (entry || cargo || field.cells.empty()) {
        for (std::size_t i=0;i<field.links.size();++i) test(i);
    } else {
        const RoadField::Cell cell{field.tile(p[0]),field.tile(p[1]),0};
        auto it=std::lower_bound(field.cells.begin(),field.cells.end(),cell);
        for (;it!=field.cells.end() && it->x==cell.x && it->y==cell.y;++it)
            if (it->link<field.links.size()) test(it->link);
    }
    return result;
}

} // namespace

std::optional<Guidance> navigate(const RoadField& field,const Location& p) noexcept {
    return project_road(field,p);
}

static std::optional<Reentry> follow(const RoadField& field,const TruckPose& p,bool cargo) {
    if (!(std::abs(p.yaw)<=4.)) return {};
    Acquisition at{};
    auto guide=project_road(field,{p.x,p.y,p.z},&at,p.yaw,cargo);
    if (!guide) return {};
    Itinerary road;
    road.dataset=field.dataset;
    road.to=field.to;
    road.closed=field.closed;
    road.marks.push_back({at.point,0});
    double travelled=0;
    for (std::size_t count=0;count<=field.links.size();++count) {
        if (at.hop.link>=field.links.size()) return {};
        const auto& link=field.links[at.hop.link];
        if (link.marks.size()<2) return {};
        const auto forward=at.hop.forward;
        const auto& end=forward ? link.back : link.front;
        if (!(end.remaining>=0 && end.factor>0 && end.factor<10000.)) return {};
        const auto last=link.marks.back().metres;
        if (count) {
            const auto& start=forward ? link.marks.front() : link.marks.back();
            const auto seam=std::sqrt(squared(road.marks.back().xyz,start.xyz));
            if (!(seam<=.051)) return {};
            travelled+=seam;
            at.along=start.metres;
        }
        const auto begin=road.length();
        for (std::size_t i=0;i<link.marks.size();++i) {
            const auto& mark=link.marks[forward ? i : link.marks.size()-1-i];
            const auto delta=forward ? mark.metres-at.along : at.along-mark.metres;
            if (delta<=0) continue;
            const auto metres=travelled+delta;
            if (!(metres>=0 && metres<=100000.) || road.marks.size()>=1000000) return {};
            const auto mm=static_cast<std::uint32_t>(std::llround(metres*1000));
            if (mm>road.length()) road.marks.push_back({mark.xyz,mm,link.width_m});
            else road.marks.back().xyz=mark.xyz;
        }
        if (road.length()>begin) road.legs.push_back({link.room,road.length(),false});
        travelled+=forward ? last-at.along : at.along;
        if (!end.then) {
            if (!(squared(road.marks.back().xyz,field.goal)<=.051*.051) || !road.length()) return {};
            road.marks.back().xyz=field.goal;
            road.metres=travelled;
            return Reentry{*guide,std::move(road)};
        }
        at.hop=*end.then;
    }
    return {}; // malformed cycle
}

std::optional<Reentry> retrace(const RoadField& field,const TruckPose& p) {
    return follow(field,p,false);
}
std::optional<Reentry> roadside_path(const RoadField& field,const Location& p,const RoadField* minor) {
    // A package can be on a service lane that ordinary route finding
    // prices at a large penalty. Project onto the same physical road in
    // both fields and compare costs before discarding restricted spans.
    if (minor) {
        if (field.dataset!=minor->dataset || field.to!=minor->to || field.goal!=minor->goal ||
            field.closed!=minor->closed) return {};
        const auto regular=project_road(field,p,nullptr,0,true);
        const auto other=project_road(*minor,p,nullptr,0,true);
        if (other && (!regular || other->cost_mm*10<regular->cost_mm))
            return follow(*minor,{p[0],p[1],p[2]},true);
    }
    return follow(field,{p[0],p[1],p[2]},true);
}

void RoadRank::opponent(std::int64_t remaining) noexcept {
    ++active_;
    if (remaining<=player_) ++ahead_;
    // Suppress rapid swaps when two trucks are side by side. The guard
    // uses the gap in road cost, even if the roads diverge in space.
    const auto gap=remaining>player_ ? remaining-player_ : player_-remaining;
    if (gap<=12000) close_=true;
}

unsigned RoadRank::place(unsigned finished,unsigned previous) const noexcept {
    const auto first=1+finished;
    if (close_ && previous) return std::clamp(previous,first,first+active_);
    return first+ahead_;
}
} // namespace reht2::sim
