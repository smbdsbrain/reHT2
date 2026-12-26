#include <reht2/sim/roadworks.hpp>
#include <reht2/sim/rockfall.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::model {
double LaneShift::blend(double along) const noexcept {
    if (!taper) return 1.;
    const double gap=from_a ? along : length-along;
    const double t=std::clamp((std::min(length,80.)-gap)/std::max(1.,std::min(length,80.)-14.),0.,1.);
    return t*t*(3.-2.*t);
}

double LaneShift::offset(double along,double normal) const noexcept {
    // WAY tracks on this divider run 0.5 m either side of the centre.
    const double aim=(closed ? 3.5 : -8.)+(taper ? 0. : .5);
    return normal+blend(along)*(aim-normal);
}

} // namespace reht2::model

namespace reht2::sim {
using namespace model;
namespace {
bool valid(const Location& p) {
    return std::all_of(p.begin(),p.end(),[](double x){return std::abs(x)<1e7;});
}

bool rollers(const std::vector<Roller>& machines,std::vector<Fence>& walls) {
    if (machines.size()>64) return false;
    for (const auto& unit:machines) {
        if (!valid(unit.position) || !std::isfinite(unit.yaw)) return false;
        const double x=std::cos(unit.yaw),y=std::sin(unit.yaw);
        // Local extents of the low collision mesh for the roller.
        const auto corner=[&](double along,double side) {
            return Location{unit.position[0]+x*along-y*side,unit.position[1]+y*along+x*side,unit.position[2]};
        };
        const auto a=corner(-3.47,1.35),b=corner(3.43,1.35),c=corner(3.43,-1.35),d=corner(-3.47,-1.35);
        walls.insert(walls.end(),{{a,b},{b,c},{c,d},{d,a}});
    }
    return true;
}

// From the hazard anchor follow both one-way chains to where they rejoin
// an undivided road. Crossing the concrete median at the first warning
// would put the cab inside the hit lines even long before the work zone.
bool dividers(const TrafficNetwork& map,RoadSite& site) {
    site.lanes.clear();
    struct Arc { std::uint32_t vertex; bool before,closed; };
    std::vector<Arc> ends;
    const auto near=[&](const Location& p) {
        return std::hypot(p[0]-site.centre[0],p[1]-site.centre[1])<2. &&
               std::abs(p[2]-site.centre[2])<3.;
    };
    const auto add=[&](std::uint32_t i,bool forward,bool closed) {
        if (!site.lanes.emplace(std::make_pair(i,forward),LaneShift{closed}).second) return;
        const auto& link=map.links[i];
        ends.push_back({forward ? link.a : link.b,true,closed});
        ends.push_back({forward ? link.b : link.a,false,closed});
    };
    for (std::uint32_t i=0;i<map.links.size();++i) {
        const auto& link=map.links[i];
        if (link.width<18. || link.legal(true)==link.legal(false) || link.marks.size()<2) continue;
        const auto& a=link.marks.front().xyz;
        const auto& b=link.marks.back().xyz;
        if (!near(a) && !near(b)) continue;
        const auto dot=(b[0]-a[0])*site.dx+(b[1]-a[1])*site.dy;
        add(i,link.legal(true),(dot>0.)==link.legal(true));
    }
    while (!ends.empty()) {
        if (site.lanes.size()>128) return false;
        const auto end=ends.back();
        ends.pop_back();
        // At a merge the opposite chain is also reachable by a U-turn.
        // Its own direction has to be traced from the hazard, independently.
        bool merge=false;
        for (const auto& link:map.links)
            if ((link.a==end.vertex || link.b==end.vertex) && link.width>=18. &&
                link.legal(true) && link.legal(false)) { merge=true; break; }
        for (std::uint32_t i=0;i<map.links.size();++i) {
            const auto& link=map.links[i];
            if (link.width<18. || (link.a!=end.vertex && link.b!=end.vertex)) continue;
            const auto forward=(link.b==end.vertex)==end.before;
            if (!link.legal(forward)) continue;
            if (link.legal(!forward)) {
                // Both directions use the same taper on this approach.
                const bool at_a=link.a==end.vertex;
                site.lanes.emplace(std::make_pair(i,forward),LaneShift{end.closed,true,at_a,link.length()});
            } else if (!merge) add(i,forward,end.closed);
        }
    }
    return true;
}
} // namespace

WorkLane WorkLane::project(const RoadSite& site,const TruckPose& p) noexcept {
    const auto x=p.x-site.centre[0],y=p.y-site.centre[1];
    if (std::abs(x)>site.half+200. || std::abs(y)>site.half+200. ||
        std::abs(p.z-site.centre[2])>18.) return {};
    const auto along=x*site.dx+y*site.dy,side=y*site.dx-x*site.dy;
    const auto facing=site.dx*std::cos(p.yaw)+site.dy*std::sin(p.yaw);
    return {along,side,facing,std::abs(side)<26. && std::abs(facing)>.6};
}

double WorkLane::adjust(const RoadSite& site) const noexcept {
    if (!inside || site.kind!=Hazard::lane) return 0.;
    // Keep a separate lane in each direction on the remaining deck.
    const double gap=std::abs(along)-site.half;
    const double t=std::clamp((92.-gap)/72.,0.,1.);
    const double aim=alignment>0. ? 3.2 : 8.4;
    return (aim-side)*t*t*(3.-2.*t)/alignment;
}

double WorkLane::limit(const RoadSite& site) const noexcept {
    if (!inside) return 1e9;
    const double at=alignment>0. ? along : -along;
    if (site.kind==Hazard::lane) {
        const double gap=std::abs(at)-site.half;
        if (gap>=165.) return 1e9;
        // A vehicle caught on the closed side after a late change cannot
        // cross the divider. Hold short of the roller until the road opens.
        if (!site.lanes.empty() && side<0. && alignment>0. && at<site.half)
            return std::sqrt(4.*std::max(0.,-at-site.half-28.));
        // Approach from either side. Allow for the trailer on the return.
        return std::sqrt(100.+4.*std::max(0.,gap-84.));
    }
    if (at>site.half+10.) return 1e9;
    return std::sqrt(4.*std::max(0.,-at-site.half-8.));
}

bool RoadWorks::distant(const Location& a,const Location& b) noexcept {
    const double x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z>500.*500.;
}

unsigned RoadWorks::interval(std::uint32_t draw) noexcept {
    return (600+draw%300)*hz;
}

// A separate subtractive stream keeps the clock deterministic until the
// complete shared order of draws by all original AI tasks is known.
std::uint32_t RoadWorks::draw() noexcept {
    cursor_=(cursor_+1)%55;
    ++draws_;
    return random_[cursor_]-=random_[(cursor_+31)%55];
}

bool RoadWorks::prepare(TrafficNetwork& map,std::uint32_t seed) {
    if (!map.events || !geometry_.empty()) return false;
    auto& events=*map.events;
    if (events.sites.empty() || events.sites.size()>256 || events.active>events.sites.size() ||
        events.clock>std::uint64_t{hz}*365*24*3600) return false;
    std::vector<Fences> groups(1+events.sites.size());
    std::vector<Fence> base;
    if (!rollers(events.permanent,base) || !groups.front().build(std::move(base))) return false;
    for (std::size_t i=0;i<events.sites.size();++i) {
        auto& site=events.sites[i];
        if (site.id.empty() || site.key.empty() || !valid(site.centre) || !valid(site.focus) ||
            !(std::abs(std::hypot(site.dx,site.dy)-1.)<1e-5 && site.half>0. && site.half<500.) ||
            site.walls.size()>4096) return false;
        if (site.kind==Hazard::lane && !dividers(map,site)) return false;
        if (site.fall && (site.kind!=Hazard::rockfall || !prepare_slide(*site.fall,map))) return false;
        auto walls=site.walls;
        if (!rollers(site.rollers,walls) || !groups[i+1].build(std::move(walls))) return false;
    }
    for (const auto& detour:map.detours)
        if (detour.blocked>=map.links.size() || detour.goals.size()!=map.goals.size() ||
            detour.stores.size()!=(map.parking ? map.parking->stores.size() : 0)) return false;
    geometry_=std::move(groups);
    // Seed via a full-period 32-bit recurrence, then warm the lagged stream.
    for (auto& x:random_) x=seed=seed*1664525u+1013904223u;
    for (unsigned i=0;i<4*55;++i) draw();
    draws_=0;
    if (events.resume) {
        const auto saved=*events.resume;
        events.resume.reset();
        return restore(map,saved);
    }
    return select(map,events.active);
}

bool RoadWorks::select(TrafficNetwork& map,unsigned number) {
    if (!map.events || number>map.events->sites.size() || geometry_.size()!=map.events->sites.size()+1)
        return false;
    if (const auto* old=map.events->current();old && old->kind==Hazard::flood)
        map.water.frames.erase("refer_"+old->key);
    const auto* next=number ? &map.events->sites[number-1] : nullptr;
    // Remove the previous diversion before applying the next one. The
    // normal costs are kept intact in the inactive table for reopening.
    for (bool on:{false,true}) for (auto& d:map.detours) {
        auto& link=map.links[d.blocked];
        const bool block=next && next->fall && d.blocked==next->fall->link;
        if (block!=on || link.closed_by_slide==on) continue;
        link.closed_by_slide=on;
        map.goals.swap(d.goals);
        if (map.parking) map.parking->stores.swap(d.stores);
    }
    if (number!=active_) ++changes_;
    map.events->active=active_=number;
    if (const auto* site=map.events->current();site && site->kind==Hazard::flood)
        map.water.frames["refer_"+site->key]=1;
    return true;
}

bool RoadWorks::update(TrafficNetwork& map,std::uint64_t now,const Location* player) {
    if (geometry_.empty() || !map.events || map.events->sites.size()+1!=geometry_.size() ||
        now<next_ || now>std::uint64_t{hz}*366*24*3600) return false;
    const auto prior=changes_;
    while (now>=next_) {
        ++cycles_;
        const auto* old=map.events->current();
        if (old && player && !distant(old->focus,*player)) ++deferred_;
        else for (unsigned i=0;i<attempts;++i) {
            ++tries_;
            const unsigned k=draw()%static_cast<unsigned>(map.events->sites.size());
            const auto& candidate=map.events->sites[k];
            if (player && !distant(candidate.focus,*player)) continue;
            if (old && !distant(old->focus,candidate.focus)) continue;
            select(map,1+k);
            break;
        }
        next_+=interval(draw());
    }
    return prior!=changes_;
}

RoadPhase RoadWorks::phase(std::uint64_t clock) const noexcept {
    return {clock,next_,active_,cursor_,cycles_,changes_,deferred_,tries_,draws_,random_};
}

bool RoadWorks::restore(TrafficNetwork& map,const RoadPhase& s) {
    // All bounds precede the switch, so a failed load keeps the old
    // geometry, goal tables, water levels and random sequence together.
    if (!map.events || s.clock>std::uint64_t{hz}*365*24*3600 ||
        s.active>map.events->sites.size() || s.cursor>=55 || s.next<=s.clock ||
        s.cycles>s.clock/first_tick || s.deferred>s.cycles ||
        s.tries<s.cycles-s.deferred || s.tries>(s.cycles-s.deferred)*attempts ||
        s.draws!=s.tries+s.cycles || s.cursor!=s.draws%55 ||
        s.next%hz || s.next<first_tick*(1+s.cycles) ||
        s.next>first_tick+std::uint64_t{s.cycles}*899*hz ||
        s.next>s.clock+899*hz ||
        std::all_of(s.random.begin(),s.random.end(),[](auto n){ return !n; }) ||
        !select(map,s.active)) return false;
    next_=s.next;
    cursor_=s.cursor;
    cycles_=s.cycles;
    changes_=s.changes;
    deferred_=s.deferred;
    tries_=s.tries;
    draws_=s.draws;
    random_=s.random;
    map.events->clock=s.clock;
    return true;
}

Contact RoadWorks::resolve(Motion& motion) const noexcept {
    if (geometry_.empty()) return {};
    auto hit=geometry_[0].resolve(motion);
    if (active_) {
        const auto other=geometry_[active_].resolve(motion);
        if (other.impulse>hit.impulse) hit=other;
    }
    return hit;
}

bool RoadWorks::clear(const TruckPose& p,double radius) const noexcept {
    return geometry_.empty() || (geometry_[0].clear(p,radius) && (!active_ || geometry_[active_].clear(p,radius)));
}
} // namespace reht2::sim
