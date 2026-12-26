#include <reht2/sim/shortcuts.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <utility>

namespace reht2::sim {
using namespace model;
namespace {
constexpr unsigned hidden=32,service=16,restricted=64;
double distance2(const Location& a,const Location& b) noexcept {
    const auto x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z;
}
bool valid(const Location& p) noexcept {
    return std::all_of(p.begin(),p.end(),[](double v){return std::abs(v)<=1e8;});
}
} // namespace

void Shortcuts::Bounds::include(const Location& p) noexcept {
    for (unsigned j=0;j<3;++j) {
        low[j]=std::min(low[j],p[j]);
        high[j]=std::max(high[j],p[j]);
    }
}

double Shortcuts::Bounds::span() const noexcept { return std::sqrt(distance2(high,low)); }

Shortcuts::Shortcuts(RoadSurvey roads):roads_(std::move(roads)) {
    const auto& links=roads_.links;
    if (links.size()>100000) throw std::invalid_argument("survey_size");
    ids_.resize(links.size(),none);
    known_.resize(links.size());
    Id n=0;
    for (const auto& r:links) {
        if (r.a>=200000 || r.b>=200000 || r.marks.size()<2 || !(r.length()>0 && r.length()<1e8))
            throw std::invalid_argument("survey_edge");
        n=std::max(n,std::max(r.a,r.b)+1);
    }
    edges_.resize(n);
    points_.resize(n);
    std::vector<bool> anchor(n);
    for (auto v:roads_.anchors) if (v<n) anchor[v]=true;
    for (Id i=0;i<links.size();++i) {
        const auto& r=links[i];
        edges_[r.a].push_back({i,r.b,true});
        edges_[r.b].push_back({i,r.a,false});
        points_[r.a]=r.marks.front().xyz;
        points_[r.b]=r.marks.back().xyz;
        Bounds box{points_[r.a],points_[r.a]};
        for (const auto& m:r.marks) {
            if (!valid(m.xyz)) throw std::invalid_argument("survey_geometry");
            box.include(m.xyz);
        }
        const auto x0=RoadField::tile(box.low[0]-RoadField::radius);
        const auto x1=RoadField::tile(box.high[0]+RoadField::radius);
        const auto y0=RoadField::tile(box.low[1]-RoadField::radius);
        const auto y1=RoadField::tile(box.high[1]+RoadField::radius);
        if (std::uint64_t(x1-x0+1)*std::uint64_t(y1-y0+1)>1000000-cells_.size())
            throw std::invalid_argument("survey_index");
        for (auto x=x0;x<=x1;++x) for (auto y=y0;y<=y1;++y) cells_.push_back({x,y,i});
    }
    std::sort(cells_.begin(),cells_.end());
    // Each connected chain ends at an explicit junction or a change of
    // visibility class. The least WAY ordinal also names isolated loops.
    for (Id i=0;i<links.size();++i) {
        const auto flags=links[i].flags;
        if (!(flags&hidden) || (flags&service) || ids_[i]!=none) continue;
        auto& b=branches_[i];
        b.bounds={points_[links[i].a],points_[links[i].a]};
        b.links.push_back(i);
        ids_[i]=i;
        for (std::size_t k=0;k<b.links.size();++k) {
            const auto& road=links[b.links[k]];
            for (const auto& m:road.marks) b.bounds.include(m.xyz);
            for (const auto v:{road.a,road.b}) {
                if (anchor[v] || edges_[v].size()!=2) continue;
                for (const auto& edge:edges_[v]) {
                    const auto j=edge.link;
                    if (ids_[j]!=none || ((links[j].flags^flags)&(hidden|service|restricted))) continue;
                    ids_[j]=i;
                    b.links.push_back(j);
                }
            }
        }
        std::sort(b.links.begin(),b.links.end());
    }
    for (auto seam:roads_.seams) {
        const auto a=seam.first,b=seam.second;
        if (a>=n || b>=n || distance2(points_[a],points_[b])>.01) throw std::invalid_argument("survey_seam");
        edges_[a].push_back({none,b,true});
        edges_[b].push_back({none,a,false});
    }
}

bool Shortcuts::visible(Id link) const noexcept {
    return link<ids_.size() && (!(roads_.links[link].flags&hidden) || (ids_[link]!=none && known_[ids_[link]]));
}

bool Shortcuts::restore(Memory state) {
    if (state.opened.size()>branches_.size() || state.visits.size()>max_drivers) return false;
    std::vector<bool> seen(ids_.size());
    for (auto id:state.opened) {
        if (!branches_.count(id) || seen[id]) return false;
        seen[id]=true;
    }
    for (const auto& pair:state.visits) {
        const auto& v=pair.second;
        const auto it=branches_.find(v.branch);
        if (it==branches_.end() || seen[v.branch] || !valid(v.bounds.low) || !valid(v.bounds.high)) return false;
        const auto& box=it->second.bounds;
        for (unsigned j=0;j<3;++j) if (v.bounds.low[j]>v.bounds.high[j] ||
            v.bounds.low[j]<box.low[j]-RoadField::radius || v.bounds.high[j]>box.high[j]+RoadField::radius) return false;
        if (v.bounds.span()*1.2>box.span()) return false;
    }
    memory_=std::move(state);
    known_=std::move(seen);
    return true;
}

std::optional<Shortcuts::Fix> Shortcuts::locate(const Location& p) const noexcept {
    if (!valid(p)) return {};
    std::optional<Fix> fix;
    const RoadField::Cell key{RoadField::tile(p[0]),RoadField::tile(p[1]),0};
    double best=RoadField::radius*RoadField::radius;
    auto it=std::lower_bound(cells_.begin(),cells_.end(),key);
    for (;it!=cells_.end() && it->x==key.x && it->y==key.y;++it) {
        const auto& road=roads_.links[it->link];
        const double radius=std::clamp(.5*road.width+1.,2.,RoadField::radius);
        for (std::size_t j=1;j<road.marks.size();++j) {
            const auto& a=road.marks[j-1];
            const auto& b=road.marks[j];
            const auto length2=distance2(a.xyz,b.xyz);
            if (!(length2>0)) continue;
            double dot=0;
            for (unsigned k=0;k<3;++k) dot+=(p[k]-a.xyz[k])*(b.xyz[k]-a.xyz[k]);
            const auto t=std::clamp(dot/length2,0.,1.);
            Location q{};
            for (unsigned k=0;k<3;++k) q[k]=a.xyz[k]+t*(b.xyz[k]-a.xyz[k]);
            const auto d=distance2(p,q);
            if (d>best || d>radius*radius || std::abs(p[2]-q[2])>4.) continue;
            // Keep the earlier ordinal on an exact junction tie.
            if (fix && d==best) continue;
            fix=Fix{static_cast<Id>(it->link),a.metres+t*(b.metres-a.metres),std::sqrt(d)};
            best=d;
        }
    }
    return fix;
}

std::optional<Shortcuts::Id> Shortcuts::observe(Id driver,const Location& p) {
    if (memory_.visits.empty()) {
        // Most of a journey is far from any hidden road. Avoid projecting
        // the cab onto every ordinary cubic in the current tile at 120 Hz.
        const RoadField::Cell key{RoadField::tile(p[0]),RoadField::tile(p[1]),0};
        auto it=std::lower_bound(cells_.begin(),cells_.end(),key);
        while (it!=cells_.end() && it->x==key.x && it->y==key.y) {
            const auto id=ids_[it->link];
            if (id!=none && !known_[id]) break;
            ++it;
        }
        if (it==cells_.end() || it->x!=key.x || it->y!=key.y) return {};
    }
    const auto fix=locate(p);
    if (!fix) return {};
    const auto id=branch(fix->link);
    auto& visits=memory_.visits;
    if (id==none || known_[id]) {
        visits.erase(driver);
        return {};
    }
    auto it=visits.find(driver);
    if (it==visits.end() || it->second.branch!=id) {
        if (it==visits.end() && visits.size()>=max_drivers) throw std::invalid_argument("too_many_map_drivers");
        visits[driver]={id,{p,p}};
        return {};
    }
    auto& box=it->second.bounds;
    box.include(p);
    if (!(box.span()*1.2>branches_.at(id).bounds.span())) return {};
    known_[id]=true;
    memory_.opened.push_back(id);
    for (it=visits.begin();it!=visits.end();) {
        if (it->second.branch==id) it=visits.erase(it);
        else ++it;
    }
    return id;
}

std::optional<Shortcuts::Id> Shortcuts::vertex(const Location& p) const noexcept {
    for (Id i=0;i<points_.size();++i) if (!edges_[i].empty() && points_[i]==p) return i;
    return {};
}

std::optional<Shortcuts::Path> Shortcuts::route(Id start,Id goal,Access access,Id blocked) const {
    return search(start,goal,access,blocked,none);
}

std::optional<Shortcuts::Path> Shortcuts::search(Id start,Id goal,Access access,Id blocked,Id current) const {
    if (start>=edges_.size() || goal>=edges_.size()) return {};
    struct Parent { double cost=std::numeric_limits<double>::infinity(); Id from=none; Arc edge{}; };
    std::vector<Parent> prev(edges_.size());
    std::set<std::pair<double,Id>> queue;
    prev[start].cost=0.;
    queue.emplace(0.,start);
    while (!queue.empty()) {
        const auto [cost,v]=*queue.begin();
        queue.erase(queue.begin());
        if (v==goal) break;
        for (const auto& a:edges_[v]) {
            auto next=cost;
            if (a.link!=none) {
                const auto& r=roads_.links[a.link];
                if (a.link==blocked || r.closed_by_slide || (r.flags&(a.forward ? 8u : 4u))) continue;
                if (access==Access::ordinary && !r.legal(a.forward)) continue;
                if (access==Access::restricted && !(r.flags&restricted)) continue;
                if (access==Access::known && (r.flags&restricted) && !visible(a.link) &&
                    (current==none || branch(a.link)!=current)) continue;
                next+=r.length()*r.weight();
            } else if (access==Access::restricted) continue;
            auto& via=prev[a.to];
            if (next>=via.cost) continue;
            queue.erase({via.cost,a.to});
            via={next,v,a};
            queue.emplace(next,a.to);
        }
    }
    if (!std::isfinite(prev[goal].cost)) return {};
    Path result;
    result.weighted=prev[goal].cost;
    for (auto i=goal;i!=start;i=prev[i].from) {
        const auto& a=prev[i].edge;
        if (a.link==none) continue;
        result.metres+=roads_.links[a.link].length();
        result.steps.push_back({a.link,a.forward});
    }
    std::reverse(result.steps.begin(),result.steps.end());
    return result;
}

std::optional<Guidance> Shortcuts::guide(const Location& p,Id goal,Id blocked) const {
    auto fix=locate(p);
    if (!fix || fix->link==blocked || goal>=points_.size()) return {};
    const auto& r=roads_.links[fix->link];
    if (r.closed_by_slide) return {};
    std::optional<Guidance> result;
    for (bool forward:{true,false}) {
        if (r.flags&(forward ? 8u : 4u)) continue;
        const auto exit=forward ? r.b : r.a;
        auto path=search(exit,goal,Access::known,blocked,branch(fix->link));
        if (!path) continue;
        const auto part=forward ? r.length()-fix->along : fix->along;
        const auto cost=std::llround(1000.*(path->weighted+part*r.weight()));
        if (result && result->cost_mm<=cost) continue;
        auto next=points_[exit];
        if (!path->steps.empty()) {
            const auto hop=path->steps.front();
            const auto& link=roads_.links[hop.link];
            next=points_[hop.forward ? link.b : link.a];
        }
        const auto direct=std::sqrt(distance2(p,points_[goal]));
        result=Guidance{cost,direct<=100 ? std::llround(1000.*direct) : cost,std::llround(1000.*fix->miss),direct<=100,points_[exit],next};
    }
    return result;
}

} // namespace reht2::sim
