#include <reht2/assets/roam.hpp>
#include <reht2/assets/map.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

namespace reht2::assets {
namespace {
using formats::Point;
using formats::Segment;
using model::RoadPoint;
struct Arc {
    std::size_t next;
    const Segment* source;
    bool reverse;
    double cost;
};

double distance(const Point& a,const Point& b) {
    return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
}
double span(const Segment& s) {
    double length=0;
    for (std::size_t i=1;i<s.points.size();++i) length+=distance(s.points[i-1],s.points[i]);
    return length;
}
Point interpolate(const std::vector<Point>& points,double t) {
    const auto mix=[](const Point& a,const Point& b,double f) {
        return Point{a[0]+(b[0]-a[0])*f,a[1]+(b[1]-a[1])*f,a[2]+(b[2]-a[2])*f};
    };
    if (points.size()>4) {
        const double k=t*double(points.size()-1);
        const auto i=std::min(std::size_t(k),points.size()-2);
        return mix(points[i],points[i+1],k-double(i));
    }
    Point work[4]{};
    std::copy(points.begin(),points.end(),work);
    for (auto n=points.size();n>1;--n)
        for (std::size_t i=1;i<n;++i) work[i-1]=mix(work[i-1],work[i],t);
    return work[0];
}
void follow(model::Trail& path,const Arc& arc,double start=0,double end=1) {
    const auto& s=*arc.source;
    const auto count=std::clamp(unsigned(std::ceil((end-start)*span(s)/2)),2u,4096u);
    for (unsigned j=0;j<=count;++j) {
        const double fraction=start+(end-start)*j/count;
        const double t=arc.reverse ? 1-fraction : fraction;
        const double width=s.width[0]*(1-t)+s.width[1]*t;
        const auto offset=width<4.5 ? 0. : std::clamp(width*.25,0.,6.)*(arc.reverse ? -1 : 1);
        const auto p=lane(s,t,offset);
        if (!path.path.empty()) {
            const auto& prev=path.path.back();
            const auto gap=std::hypot(p.x-prev.x,p.y-prev.y);
            if (gap<.15) continue;
            path.length+=gap;
        }
        path.path.push_back(p);
    }
}
} // namespace

model::RoadPoint lane(const formats::Segment& s,double fraction,double offset) {
    if (s.points.empty()) return {};
    const auto t=std::clamp(fraction,0.,1.);
    const auto center=interpolate(s.points,t);
    const auto a=interpolate(s.points,std::max(0.,t-.001));
    const auto b=interpolate(s.points,std::min(1.,t+.001));
    const auto dx=b[0]-a[0],dy=b[1]-a[1];
    const auto length=std::hypot(dx,dy);
    if (length<1e-8) return {center[0],center[1],center[2]};
    return {center[0]+dy*offset/length,center[1]-dx*offset/length,center[2]};
}

base::Result<model::RoadChart> chart(const Catalog& catalog) {
    auto atlas=road_atlas(catalog);
    if (auto* problem=std::get_if<base::Diagnostic>(&atlas)) return *problem;
    model::RoadChart out;
    out.atlas=std::get<model::RoadAtlas>(std::move(atlas));
    std::size_t count=0;
    for (auto& map:catalog.maps) for (auto& room:map.way.rooms) for (auto& s:room.segments) {
        if ((s.flags&64) || s.points.size()<2) continue;
        const auto n=s.points.size()>4 ? s.points.size()-1 : s.points.size()==2 ? 1u : 12u;
        count+=n+1;
        if (count>500000) return base::Diagnostic{map.path,s.offset,"chart","point_limit"};
        auto& line=out.lines.emplace_back();
        line.reserve(n+1);
        for (std::size_t i=0;i<=n;++i) line.push_back(lane(s,double(i)/double(n)));
    }
    return out;
}

base::Result<model::Trail> trail(const Catalog& catalog,const std::string& from,const std::string& to) {
    using Step=std::pair<double,std::size_t>;
    std::map<Point,std::size_t> ids;
    std::vector<std::vector<Arc>> edges;
    auto id=[&](const Point& key) {
        auto slot=ids.emplace(key,ids.size());
        if (slot.second) edges.emplace_back();
        return slot.first->second;
    };
    std::vector<const Segment*> starts,goals;
    const Segment* first=nullptr;
    const Segment* last=nullptr;
    // Enter an undiscovered branch only when the caller names a room
    // with no regular access. Ordinary routes must keep to the known roads.
    bool hidden=false;
    for (auto& map:catalog.maps) for (auto& room:map.way.rooms) {
        if (room.name!=from && room.name!=to) continue;
        if (!room.segments.empty() && std::all_of(room.segments.begin(),room.segments.end(),
                [](auto& s){return bool(s.flags&64);})) hidden=true;
    }
    for (auto& map:catalog.maps) for (auto& room:map.way.rooms) for (auto& s:room.segments) {
        if (s.points.size()<2 || (!hidden && (s.flags&64)) || (s.flags&12)==12) continue;
        const auto a=id(s.points.front()),b=id(s.points.back());
        const auto d=span(s);
        if (!(d>.001 && d<20000)) continue;
        if (!(s.flags&8)) edges[a].push_back({b,&s,false,d});
        if (!(s.flags&4)) edges[b].push_back({a,&s,true,d});
        const auto choose=[&](const Segment*& best) {
            if (!best || (bool(best->flags&32)!=bool(s.flags&32) ? bool(best->flags&32) : d>span(*best))) best=&s;
        };
        if (room.name==from) { choose(first); starts.push_back(&s); }
        if (room.name==to) { choose(last); goals.push_back(&s); }
    }
    const auto invalid=[&](const char* reason){return base::Diagnostic{"ENV",0,"trail",reason};};
    if (!first || (!to.empty() && !last)) return invalid("no_segment");
    model::Trail route;
    route.from=from; route.to=to;
    if (!last || first==last) {
        follow(route,{0,first,bool(first->flags&8),0},.2,.86);
    } else {
        const auto start=edges.size(),goal=start+1;
        edges.resize(goal+1);
        // Opposite carriageways have separate endpoints. Both may be legal
        // origins and destinations, with different approaches to the room.
        for (bool reverse:{false,true}) {
            for (auto s:starts) if (!(s->flags&(reverse?4u:8u)) && (s->flags&32)==(first->flags&32)) {
                auto i=ids.at(reverse ? s->points.front():s->points.back());
                edges[start].push_back({i,s,reverse,span(*s)*.5});
            }
            for (auto s:goals) if (!(s->flags&(reverse?4u:8u)) && (s->flags&32)==(last->flags&32)) {
                auto i=ids.at(reverse ? s->points.back():s->points.front());
                edges[i].push_back({goal,s,reverse,span(*s)*.5});
            }
        }
        std::vector<double> cost(edges.size(),std::numeric_limits<double>::infinity());
        std::vector<std::pair<std::size_t,Arc>> back(edges.size());
        std::priority_queue<Step,std::vector<Step>,std::greater<Step>> pending;
        cost[start]=0;
        pending.emplace(0.,start);
        while (!pending.empty()) {
            const auto [v,i]=pending.top(); pending.pop();
            if (i==goal) break;
            if (v>cost[i]) continue;
            for (const auto& arc:edges[i]) {
                const auto n=arc.next;
                if (v+arc.cost>=cost[n]) continue;
                cost[n]=v+arc.cost;
                back[n]={i,arc};
                pending.emplace(cost[n],n);
            }
        }
        if (!std::isfinite(cost[goal])) return invalid("disconnected");
        std::vector<Arc> steps;
        for (auto i=goal;i!=start;i=back[i].first) steps.push_back(back[i].second);
        for (auto i=steps.rbegin();i!=steps.rend();++i)
            follow(route,*i,i==steps.rbegin()?.5:0.,i->next==goal?.5:1.);
    }
    if (route.path.size()<2) return invalid("empty");
    const auto& p=route.path[0];
    const auto& q=route.path[1];
    route.start={p.x,p.y,p.z,std::atan2(q.y-p.y,q.x-p.x),0,0};
    return route;
}
} // namespace reht2::assets
