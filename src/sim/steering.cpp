#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double pi = 3.14159265358979323846;
double grid(double x, double n) { return std::round(x*n)/n; }
}

bool steer(TruckPose& p, Turn key, double ds,double side_limit) noexcept {
    if (!(side_limit>=0 && std::abs(ds)<=2 && std::abs(p.x)<1e7 && std::abs(p.y)<1e7 &&
          std::abs(p.yaw)<=4 && std::abs(p.wheel)<=.6 && std::abs(p.yaw_rate)<=2)
        || key<Turn::centre || key>Turn::right) return false;
    const double speed = std::abs(ds)*hz;
    // Effective bicycle parameters for the loaded ZIL. The observed keyboard
    // ramp falls as speed rises. Releasing the key self-centres the wheel.
    const auto rate = std::clamp(.415-.0125*speed,.10,.415);
    // The limit is for cab yaw response, including slip at road speed.
    const double lateral = 4.+std::clamp((speed-14.)*.25,0.,1.);
    const auto limit = std::atan(steering_base_m*lateral/std::max(24.,speed*speed));
    const auto delta = (key==Turn::left ? 1 : -1)*rate/hz;
    p.wheel = key==Turn::centre ? p.wheel*(1-5.2/hz) : p.wheel+delta;
    p.wheel = grid(std::clamp(p.wheel,-limit,limit),1e9);
    if (std::abs(p.wheel)<1e-5) p.wheel=0;
    if (ds==0) { p.yaw_rate=0; return true; }
    const auto wanted = ds*hz*std::tan(p.wheel)/steering_base_m;
    const auto yaw_limit = std::min(1.5,std::min(lateral,side_limit)/speed);
    const auto response = p.yaw_rate+(wanted-p.yaw_rate)*.20;
    p.yaw_rate = grid(std::clamp(response,-yaw_limit,yaw_limit),1e9);
    const auto dh = p.yaw_rate/hz;
    const auto angle = p.yaw+dh*.5;
    // A turn translates the point at the cab as well as rotating it.
    const auto side = 2*cab_lever_m*std::sin(.5*dh);
    p.x = grid(p.x+ds*std::cos(angle)-side*std::sin(angle),1e8);
    p.y = grid(p.y+ds*std::sin(angle)+side*std::cos(angle),1e8);
    p.yaw = grid(std::remainder(p.yaw+dh,2*pi),1e10);
    return true;
}

bool project(const Itinerary& route, const TruckPose& p, RoadPosition& road) noexcept {
    // Local arc window prevents switching to a parallel road at a crossing.
    // Height follows the chosen WAY span. XY is never reprojected onto it.
    constexpr std::uint32_t window=6000;
    if (route.marks.size()<2 || road.mm>route.length() || route.length()>100000000) return false;
    const auto lo=road.mm>window ? road.mm-window : 0;
    const auto hi=road.mm+window;
    auto it=std::upper_bound(route.marks.begin(),route.marks.end(),lo,
        [](auto mm,const RoadMark& a) { return mm<a.mm; });
    if (it==route.marks.begin()) return false;
    double best=1e16;
    RoadPosition result{};
    for (;it!=route.marks.end() && (it-1)->mm<=hi;++it) {
        const auto& a=*(it-1);
        const auto& b=*it;
        const double x=b.xyz[0]-a.xyz[0], y=b.xyz[1]-a.xyz[1], z=b.xyz[2]-a.xyz[2];
        const double len2=x*x+y*y;
        if (len2<1e-12 || a.mm>=b.mm) continue;
        const double u=p.x-a.xyz[0], v=p.y-a.xyz[1];
        const double t=std::clamp((x*u+y*v)/len2,0.,1.);
        const auto mm=a.mm+t*(b.mm-a.mm);
        if (mm<lo || mm>hi) continue;
        const double d2=(u-x*t)*(u-x*t)+(v-y*t)*(v-y*t);
        if (!(d2<best)) continue;
        best=d2;
        result={static_cast<std::uint32_t>(mm+.5),(v*x-u*y)/std::sqrt(len2),
                z/std::sqrt(len2),a.xyz[2]+t*z};
    }
    if (best>=1e16) return false;
    road=result;
    return true;
}

bool nearest_station(const Itinerary& route,const TruckPose& p,RoadPosition& road) noexcept {
    if (route.marks.size()<2 || route.marks.front().mm || route.length()>100000000) return false;
    double best=1.e16;
    RoadPosition result{};
    for (auto i=route.marks.begin()+1;i!=route.marks.end();++i) {
        const auto& a=*(i-1);
        if (a.mm>=i->mm) return false;
        const double x=i->xyz[0]-a.xyz[0],y=i->xyz[1]-a.xyz[1],z=i->xyz[2]-a.xyz[2];
        const double norm=x*x+y*y;
        if (!(norm>1.e-12)) continue;
        const double u=p.x-a.xyz[0],v=p.y-a.xyz[1],w=p.z-a.xyz[2];
        const auto t=std::clamp((x*u+y*v)/norm,0.,1.);
        const auto dist=(u-x*t)*(u-x*t)+(v-y*t)*(v-y*t)+(w-z*t)*(w-z*t);
        if (!(dist<best)) continue;
        best=dist;
        result={static_cast<unsigned>(a.mm+t*(i->mm-a.mm)+.5),(v*x-u*y)/std::sqrt(norm),
                z/std::sqrt(norm),a.xyz[2]+t*z};
    }
    if (best>=1.e16) return false;
    road=result;
    return true;
}

bool crosses(const ReceivingArea& area, const TruckPose& a, const TruckPose& b) noexcept {
    // Segment/box clipping in the warehouse frame. A missed waypoint can
    // never confer a payment. A single tick may traverse an entire corner.
    double enter=0, leave=1;
    const auto clip=[&](double u, double v, double half) {
        if (!(half>0 && std::isfinite(half) && std::isfinite(u) && std::isfinite(v))) return false;
        if (u==v) return std::abs(u)<=half;
        auto t=(-half-u)/(v-u), s=(half-u)/(v-u);
        if (t>s) std::swap(t,s);
        enter=std::max(enter,t);
        leave=std::min(leave,s);
        return enter<=leave;
    };
    const auto x=[&](const TruckPose& p) {
        return (p.x-area.centre[0])*area.c+(p.y-area.centre[1])*area.s;
    };
    const auto y=[&](const TruckPose& p) {
        return (p.y-area.centre[1])*area.c-(p.x-area.centre[0])*area.s;
    };
    return clip(x(a),x(b),area.half_x) && clip(y(a),y(b),area.half_y) &&
           clip(a.z-area.centre[2],b.z-area.centre[2],area.half_z);
}

bool inside(const ReceivingArea& area, const TruckPose& p) noexcept {
    return crosses(area,p,p);
}

} // namespace reht2::sim
