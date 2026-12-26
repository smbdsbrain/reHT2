#include <reht2/sim/rockfall.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
namespace {
using namespace model;

struct V {
    double x,y,z;
    V operator+(V b) const { return {x+b.x,y+b.y,z+b.z}; }
    V operator-(V b) const { return {x-b.x,y-b.y,z-b.z}; }
    V operator*(double k) const { return {x*k,y*k,z*k}; }
    double dot(V b) const { return x*b.x+y*b.y+z*b.z; }
    V cross(V b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    double len2() const { return dot(*this); }
};

V vertex(const Location& p) { return {p[0],p[1],p[2]}; }
V origin(const TruckPose& p) { return {p.x,p.y,p.z}; }
V axis(const TruckPose& p) { return {std::cos(p.yaw),std::sin(p.yaw),0.}; }

struct Ball {
    V at,step;
    double radius;
    bool test;

    void accept(Contact& hit,double time,V normal) const {
        if (time>hit.time || time<0.) return;
        const double closing=test ? 1. : -normal.dot(step)*hz;
        if (!(closing>1e-7) || (time==hit.time && closing<=hit.impulse)) return;
        const auto p=at+step*time-normal*radius;
        hit={time,normal.x,normal.y,closing,p.x,p.y};
    }

    // The part of the ray perpendicular to an edge has a circular
    // boundary. A zero-length edge here denotes a vertex sphere.
    void edge(Contact& hit,V a,V line) const {
        const auto len=line.len2();
        const auto scale=len>1e-16 ? 1./len : 0.;
        const auto f=(at-a).dot(line)*scale,g=step.dot(line)*scale;
        const auto p=at-a-line*f,d=step-line*g;
        const auto c=p.len2()-radius*radius;
        double t=0.;
        if (c>0.) {
            const auto v=d.len2(),b=p.dot(d);
            if (v<=1e-20 || b>=0. || b*b<v*c) return;
            t=c/(-b+std::sqrt(std::max(0.,b*b-v*c)));
        }
        if (t>hit.time || f+t*g<0. || f+t*g>1.) return;
        const auto n=p+d*t;
        if (n.len2()>1e-16) accept(hit,t,n*(1./std::sqrt(n.len2())));
        else if (test) accept(hit,t,{1.,0.,0.});
    }

    void face(Contact& hit,V a,V b,V c,V normal) const {
        const auto height=(at-a).dot(normal);
        const auto n=height>=0. ? normal : normal*(-1.);
        const auto gap=std::abs(height)-radius;
        const auto approach=-step.dot(n);
        if (gap>0. && approach<=0.) return;
        const auto t=gap<=0. ? 0. : gap/approach;
        if (t>hit.time) return;
        const auto p=at+step*t;
        if ((b-a).cross(p-a).dot(normal)>=-1e-8 && (c-b).cross(p-b).dot(normal)>=-1e-8 &&
            (a-c).cross(p-c).dot(normal)>=-1e-8) {
            accept(hit,t,n);
            return;
        }
        edge(hit,a,b-a);
        edge(hit,b,c-b);
        edge(hit,c,a-c);
        edge(hit,a,{});
        edge(hit,b,{});
        edge(hit,c,{});
    }
};

// Model the lower body and the taller truck cab separately. This sweep
// tests the actual triangles, so tunnel roofs and overpasses remain open.
Contact sweep(const RoadEvents& events,const Motion& move,double probe=0.) {
    const auto p=origin(move.from),q=origin(move.to);
    const auto back=axis(move.from),tail=axis(move.to);
    const bool car=move.body==Body::car;
    const auto radius=probe>0. ? probe : hull_radius(move.body);
    const auto count=probe>0. ? 1 : car ? 3 : 5;
    const double reach=radius+7.;
    Contact hit;
    for (std::size_t i=0;i<events.sites.size();++i) {
        const auto& site=events.sites[i];
        if (!site.fall) continue;
        const auto& frame=site.fall->frames[events.active==i+1 ? 1 : 0];
        const auto low=vertex(frame.low),high=vertex(frame.high);
        if (std::min(p.x,q.x)>high.x+reach || std::max(p.x,q.x)<low.x-reach ||
            std::min(p.y,q.y)>high.y+reach || std::max(p.y,q.y)<low.y-reach ||
            std::min(p.z,q.z)>high.z+reach || std::max(p.z,q.z)<low.z-reach) continue;
        const auto mesh=[&](const auto& triangles,bool road) {
            for (const auto& f:triangles) {
                const auto a=vertex(f[0]),b=vertex(f[1]),c=vertex(f[2]);
                if (std::max({a.x,b.x,c.x})+reach<std::min(p.x,q.x) ||
                    std::min({a.x,b.x,c.x})-reach>std::max(p.x,q.x) ||
                    std::max({a.y,b.y,c.y})+reach<std::min(p.y,q.y) ||
                    std::min({a.y,b.y,c.y})-reach>std::max(p.y,q.y)) continue;
                auto n=(b-a).cross(c-a);
                if (n.len2()<1e-12) continue;
                n=n*(1./std::sqrt(n.len2()));
                // Reachable deck faces support wheels. Only a steep lip
                // of a folded roadway can arrest a vehicle on the WAY.
                if (road && std::abs(n.z)>.8) continue;
                for (int j=0;j<count;++j) {
                    const double offset=-j*(car ? 1.25 : 1.6);
                    const auto from=p+back*offset,delta=q+tail*offset-from;
                    Ball{from+V{0.,0.,radius},delta,radius,probe>0.}.face(hit,a,b,c,n);
                    if (!car && !probe && j<2)
                        Ball{from+V{0.,0.,2.25},delta,radius,false}.face(hit,a,b,c,n);
                }
            }
        };
        mesh(frame.rock,false);
        mesh(frame.road,true);
    }
    return hit;
}
} // namespace

bool prepare_slide(model::Rockfall& fall,const model::TrafficNetwork& map) {
    for (auto& frame:fall.frames) {
        if (frame.rock.empty() || frame.road.size()+frame.rock.size()>2048) return false;
        frame.low=frame.high=frame.rock.front()[0];
        for (const auto* mesh:{&frame.rock,&frame.road}) for (const auto& tri:*mesh)
            for (const auto& p:tri) for (unsigned j=0;j<3;++j) {
                if (!(std::abs(p[j])<1e7)) return false;
                frame.low[j]=std::min(frame.low[j],p[j]);
                frame.high[j]=std::max(frame.high[j],p[j]);
            }
    }
    fall.link=~std::uint32_t{0};
    for (std::uint32_t i=0;i<map.links.size();++i) {
        const auto& link=map.links[i];
        if (link.marks.size()<2 || !fall.matches(link.marks.front().xyz,link.marks.back().xyz)) continue;
        if (fall.link<map.links.size()) return false;
        fall.link=i;
    }
    return true;
}

bool slide_clear(const model::RoadEvents& events,const model::TruckPose& p,double radius) noexcept {
    return radius>0. && radius<10. && std::abs(p.x)<1e7 && std::abs(p.y)<1e7 && std::abs(p.z)<1e7 &&
           std::isfinite(p.yaw) && !sweep(events,{p,p,1.,0.},radius);
}

Contact resolve_slide(const model::RoadEvents& events,Motion& move) noexcept {
    if (!(move.mass>0. && move.mass<=1e7 && std::isfinite(move.speed) &&
          std::isfinite(move.from.yaw) && std::isfinite(move.to.yaw) &&
          (origin(move.to)-origin(move.from)).len2()<=10000.)) return {};
    auto hit=sweep(events,move);
    if (!hit) return {};
    // The current vehicle solver constrains the chassis to the road.
    // Arrest the step at first contact without inventing vertical energy.
    const auto dv=std::min(hit.impulse,std::abs(move.speed));
    hit.impulse=dv*move.mass;
    auto& p=move.to;
    const auto& q=move.from;
    p.x=q.x+(p.x-q.x)*hit.time;
    p.y=q.y+(p.y-q.y)*hit.time;
    p.z=q.z+(p.z-q.z)*hit.time;
    p.yaw=q.yaw+std::remainder(p.yaw-q.yaw,6.283185307179586)*hit.time;
    p.yaw_rate=0.;
    move.speed=std::copysign(std::sqrt(std::max(0.,move.speed*move.speed-dv*dv)),move.speed);
    return hit;
}

} // namespace reht2::sim
