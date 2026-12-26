#include <reht2/sim/roam.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
namespace {
using namespace model;

double side(const Portal& link,const RoadPoint& p) {
    return (link.b.x-link.a.x)*(p.y-link.a.y)-(link.b.y-link.a.y)*(p.x-link.a.x);
}
double gap(const RoadPoint& a,const RoadPoint& b) {
    return std::hypot(a.x-b.x,a.y-b.y);
}
std::optional<double> plane(const Pavement& t,const RoadPoint& p) {
    const auto& a=t[0];
    const auto x=t[1].x-a.x,y=t[1].y-a.y,u=t[2].x-a.x,v=t[2].y-a.y;
    const auto det=x*v-y*u;
    if (std::abs(det)<1e-10) return {};
    const auto s=((p.x-a.x)*v-(p.y-a.y)*u)/det;
    const auto r=((p.y-a.y)*x-(p.x-a.x)*y)/det;
    if (s< -1e-7 || r< -1e-7 || s+r>1.0000001) return {};
    return a.z+s*(t[1].z-a.z)+r*(t[2].z-a.z);
}
} // namespace

unsigned transit(const RoadCell& room,RoadPoint from,RoadPoint to) noexcept {
    double first=2;
    unsigned next=room.id;
    for (const auto& portal:room.exits) {
        const auto before=side(portal,from),after=side(portal,to);
        if (before>0 || after<=0 || !portal.target) continue;
        const double t=before/(before-after);
        if (t>=first) continue;
        const double z=from.z+t*(to.z-from.z);
        if (z<std::min(portal.a.z,portal.b.z)-.25 || z>std::max(portal.a.z,portal.b.z)+.25) continue;
        const auto x=from.x+(to.x-from.x)*t-portal.a.x,y=from.y+(to.y-from.y)*t-portal.a.y;
        const auto dx=portal.b.x-portal.a.x,dy=portal.b.y-portal.a.y;
        if (x*dx+y*dy<0 || x*dx+y*dy>dx*dx+dy*dy) continue;
        first=t;
        next=portal.target;
    }
    return next;
}

std::optional<SupportPoint> footing(const RoadWindow& road,unsigned id,RoadPoint p) noexcept {
    const auto* active=road.find(id);
    if (!active) return {};
    std::optional<SupportPoint> best;
    double score=1e9;
    for (const auto& room:road.cells) {
        const auto put=[&](double z,unsigned kind,double offset) {
            // Search around the expected tyre contact, not the top deck.
            if (z>p.z+1.25 || z<p.z-18.) return;
            const double cost=std::abs(z-p.z)+offset+(id==room.id ? 0. : .001);
            if (cost<score) { score=cost; best=SupportPoint{z,kind,room.id}; }
        };
        for (std::size_t i=0;i<room.faces.size() && i<room.material.size();++i)
            if (auto z=plane(room.faces[i],p)) put(*z,room.material[i],room.guide_surface && i>=room.instance_faces ? .4 : room.material[i] ? 0. : .6);
        if (room.terrain) {
            if (auto z=room.terrain->height(p.x,p.y)) put(*z,1,.05);
        }
        // Type 12 has no boundary of its own. Only enable the active plane
        // and the adjacent side of an exit underneath an outlying wheel.
        if (room.levels.empty()) continue;
        if (room.id!=id) {
            bool near=false;
            for (const auto& link:active->exits)
                if (link.target==room.id && side(link,p)>=0) near=true;
            if (!near) continue;
        }
        for (std::size_t j=0;j<room.levels.size() && j<room.level_material.size();++j)
            put(room.levels[j],room.level_material[j],.25);
    }
    return best;
}

void dent(TripState& to,Strike hit) noexcept {
    if (hit.speed<1.5) return;
    const unsigned col=hit.left>.42 ? 0u : hit.left<-.42 ? 2u : 1u;
    const unsigned zone=hit.along>1.2 ? col : hit.along< -1.2 ? 5+col : hit.left>0 ? 3u : 4u;
    to.dents[zone]=std::min(4u,to.dents[zone]+(hit.speed>=14. ? 3u : hit.speed>=7. ? 2u : 1u));
}

bool contact(const RoadWindow& road,const TripState& from,TripState& to,bool damage,Strike* hit) noexcept {
    const double travel=std::hypot(to.x-from.x,to.y-from.y);
    const int steps=1+int(std::min(16.,travel/.2));
    for (int i=1;i<=steps;++i) {
        const double f=double(i)/steps;
        const double yaw=from.yaw+f*(to.yaw-from.yaw),c=std::cos(yaw),s=std::sin(yaw);
        const auto x=from.x+f*(to.x-from.x),y=from.y+f*(to.y-from.y);
        for (const auto& cell:road.cells) for (const auto& wall:cell.walls) {
            const auto& a=wall[0]; const auto& b=wall[1];
            if (x<std::min(a.x,b.x)-3 || x>std::max(a.x,b.x)+3 ||
                y<std::min(a.y,b.y)-3 || y>std::max(a.y,b.y)+3) continue;
            const double dx=b.x-a.x,dy=b.y-a.y,len=dx*dx+dy*dy;
            for (double offset:{half_base,0.,-half_base}) {
                const double u=x+c*offset-a.x,v=y+s*offset-a.y;
                const double at=len>0 ? std::clamp((u*dx+v*dy)/len,0.,1.) : 0.;
                const double z=a.z+at*(b.z-a.z);
                if (z<from.z-2.6 || z>from.z+2.3) continue;
                const double rx=at*dx-u,ry=at*dy-v;
                if (rx*rx+ry*ry>=1.05*1.05) continue;
                const Strike crash{std::abs(from.drive.speed_m_s),offset+rx*c+ry*s,ry*c-rx*s};
                if (hit) *hit=crash;
                if (damage) dent(to,crash);
                return true;
            }
        }
    }
    return false;
}

TripInput Cruise::command(const Trail& path,const TripState& s,std::optional<std::size_t> stop) noexcept {
    TripInput out;
    out.pedals.selector=Selector::drive;
    const auto& pts=path.path;
    if (pts.empty()) { out.pedals.brake=1000; return out; }
    const auto end=stop && *stop<pts.size() ? *stop+1 : pts.size();
    const RoadPoint here{s.x,s.y,s.z};
    cursor_=std::min(cursor_,end-1);
    // Limit progression to the next few samples to avoid snapping across hairpins.
    const auto limit=std::min(cursor_+5,end);
    auto nearest=gap(here,pts[cursor_]);
    for (auto k=cursor_+1;k<limit;++k) {
        const auto d=gap(here,pts[k]);
        // A lane offset can leave a short sideways step at a junction.
        // Look past it, but never skip a full bend on a crossing road.
        if (d>nearest+1.5) break;
        if (d<nearest) {nearest=d; cursor_=k;}
    }
    const auto speed=std::abs(s.drive.speed_m_s);
    auto j=cursor_;
    const double aim=std::clamp(4.+speed*.5,4.,13.);
    while (j+1<end && gap(here,pts[j])<aim) ++j;
    const double dx=pts[j].x-s.x,dy=pts[j].y-s.y;
    const double steer=std::atan2(4*half_base*(dy*std::cos(s.yaw)-dx*std::sin(s.yaw)),
                                  std::max(1.,dx*dx+dy*dy));
    out.steer=int(std::clamp(std::round(steer*1000/.48),-1000.,1000.));
    const auto range=gap(here,pts[end-1]);
    double bend_limit=15.;
    for (std::size_t k=cursor_;k+4<end && k<cursor_+12;++k) {
        const auto& a=pts[k]; const auto& b=pts[k+2]; const auto& c=pts[k+4];
        const double turn=std::abs((b.x-a.x)*(c.y-b.y)-(b.y-a.y)*(c.x-b.x));
        if (turn<.001) continue;
        const double radius=gap(a,b)*gap(b,c)*gap(a,c)/(2*turn);
        bend_limit=std::min(bend_limit,std::sqrt(3.2*std::max(5.,radius)+6.*gap(here,a)));
    }
    // Start braking before the last look-ahead point. The remaining arc
    // length keeps a nearby finish behind a hairpin from stopping us early.
    double left=gap(here,pts[j]);
    for (auto k=j+1;k<end && left<150.;++k)
        left+=gap(pts[k-1],pts[k]);
    const double target=std::min(bend_limit/(1.+std::abs(steer)*2.5),
                                 std::sqrt(std::max(0.,2.6*(left-1.))));
    if (cursor_+4>=end && (range<2.5 ||
            (pts[end-1].x-s.x)*std::cos(s.yaw)+(pts[end-1].y-s.y)*std::sin(s.yaw)<0))
        out.pedals.brake=1000;
    else if (speed>target+.25) out.pedals.brake=unsigned(std::min(900.,(speed-target)*200));
    else out.pedals.throttle=unsigned(std::clamp(250.+350.*(target-speed),0.,1000.));
    return out;
}
bool Cruise::arrived(const Trail& path,const TripState& s) const noexcept {
    return !path.path.empty() && cursor_+4>=path.path.size() &&
           gap(path.path.back(),{s.x,s.y,s.z})<3. && std::abs(s.drive.speed_m_s)<.05;
}
} // namespace reht2::sim
