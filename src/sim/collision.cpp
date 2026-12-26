#include <reht2/sim/collision.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {

double RearSweep::reach() const noexcept {
    return std::max(8.,std::max(std::abs(from.x)+std::abs(from.y),
                                std::abs(to.x)+std::abs(to.y))+span+1.23);
}

model::TruckPose RearSweep::axle(const model::TruckPose& cab) const noexcept {
    if (!*this) return cab;
    return {cab.x+from.x-std::cos(from.yaw)*span,cab.y+from.y-std::sin(from.yaw)*span,
            cab.z+from.z,from.yaw};
}

namespace {
using model::TruckPose;
struct XY {
    double x,y;
    XY operator+(XY b) const { return {x+b.x,y+b.y}; }
    XY operator-(XY b) const { return {x-b.x,y-b.y}; }
    XY operator*(double k) const { return {x*k,y*k}; }
    double dot(XY b) const { return x*b.x+y*b.y; }
    double square() const { return dot(*this); }
};
XY xy(const TruckPose& p) { return {p.x,p.y}; }
XY axis(const TruckPose& p) { return {std::cos(p.yaw),std::sin(p.yaw)}; }
int cell(double x) { return static_cast<int>(std::floor(x/32)); }
bool valid(const Motion& m) {
    for (auto p:{&m.from,&m.to})
        if (!(std::abs(p->x)<1e7 && std::abs(p->y)<1e7 && std::abs(p->z)<1e7 &&
              std::isfinite(p->yaw))) return false;
    if (!(m.rear.span>=0 && m.rear.span<=60)) return false;
    if (m.rear) for (const auto* p:{&m.rear.from,&m.rear.to})
        if (!(std::abs(p->x)<=64 && std::abs(p->y)<=64 && std::abs(p->z)<=16 && std::abs(p->yaw)<=4)) return false;
    return m.mass>0 && m.mass<=1e7 && std::isfinite(m.speed) &&
           (xy(m.to)-xy(m.from)).square()<=10000;
}

// A row of overlapping circular sections also sweeps the rear on turns.
// At 120 Hz the chord between each pair of section centres is the sweep.
struct Hull {
    XY start,step,back,turn;
    double radius;
    int count;
    double z,dz;
    explicit Hull(const Motion& m) : start(xy(m.from)),step(xy(m.to)-start),
        back(axis(m.from)*(m.body==model::Body::car ? -1.25 : -1.6)),
        turn(axis(m.to)*(m.body==model::Body::car ? -1.25 : -1.6)-back),
        radius(hull_radius(m.body)),
        count(m.body==model::Body::car ? 3 : 5),z(m.from.z),dz(m.to.z-m.from.z) {}
    void tail(const RearSweep& r) {
        const auto n=std::ceil(r.span/1.6);
        const auto pitch=-r.span/n;
        start=start+XY{r.from.x,r.from.y};
        step=step+XY{r.to.x-r.from.x,r.to.y-r.from.y};
        back=XY{std::cos(r.from.yaw),std::sin(r.from.yaw)}*pitch;
        turn=XY{std::cos(r.to.yaw),std::sin(r.to.yaw)}*pitch-back;
        count=static_cast<int>(n)+1;
        radius=hull_radius(model::Body::truck);
        z+=r.from.z;
        dz+=r.to.z-r.from.z;
    }
};

struct Sweep {
    XY p,delta;
    double radius,z,dz;
    void consider(Contact& hit,double t,XY n,double height) const {
        if (t<0 || t>hit.time || std::abs(z+t*dz-height)>2.5) return;
        const double closing=-delta.dot(n)*model::hz;
        if (!(closing>1e-7) || (t==hit.time && closing<=hit.impulse)) return;
        const auto point=p+delta*t-n*radius;
        hit={t,n.x,n.y,closing,point.x,point.y};
    }

    // First root of |p + delta*t - centre|^2 = radius^2. Touching
    // and separating pairs are free to leave without another impulse.
    void end(Contact& hit,XY centre,double height) const {
        const auto rel=p-centre;
        const double b=rel.dot(delta), a=delta.square(), c=rel.square()-radius*radius;
        if (b>=0 || a<1e-20) return;
        const double disc=b*b-a*c;
        if (disc<0) return;
        const double t=c<=0 ? 0 : c/(-b+std::sqrt(disc));
        if (t>hit.time) return;
        const auto normal=rel+delta*t;
        if (normal.square()>1e-18)
            consider(hit,t,normal*(1/std::sqrt(normal.square())),height);
    }

    void segment(Contact& hit,const model::Fence& wall) const {
        const XY a{wall.a[0],wall.a[1]}, b{wall.b[0],wall.b[1]};
        const auto line=b-a;
        const double length2=line.square();
        const auto rel=p-a;
        const double projection=rel.dot(line)/length2;
        const auto nearest=a+line*std::clamp(projection,0.,1.);
        const auto reach=radius+std::abs(delta.x)+std::abs(delta.y);
        if ((nearest-p).square()>reach*reach) return;
        auto n=XY{-line.y,line.x}*(1/std::sqrt(length2));
        if (rel.dot(n)<0) n=n*(-1);
        const auto approach=-delta.dot(n);
        if (approach>0) {
            const double t=std::max(0.,(rel.dot(n)-radius)/approach);
            if (t<=hit.time) {
                const auto u=(rel+delta*t).dot(line)/length2;
                if (u>=0 && u<=1)
                    consider(hit,t,n,wall.a[2]+(wall.b[2]-wall.a[2])*u);
            }
        }
        end(hit,a,wall.a[2]);
        end(hit,b,wall.b[2]);
    }
};

TruckPose at(const Motion& m,double t) {
    auto p=m.to;
    p.x=m.from.x+(m.to.x-m.from.x)*t;
    p.y=m.from.y+(m.to.y-m.from.y)*t;
    p.z=m.from.z+(m.to.z-m.from.z)*t;
    p.yaw=m.from.yaw+std::remainder(m.to.yaw-m.from.yaw,6.283185307179586)*t;
    return p;
}
} // namespace

bool Fences::build(std::vector<model::Fence> walls) {
    if (walls.size()>100000) return false;
    decltype(cells_) cells;
    std::size_t refs=0;
    for (std::size_t i=0;i<walls.size();++i) {
        const auto& a=walls[i].a;
        const auto& b=walls[i].b;
        for (auto p:{a,b}) for (double v:p) if (!(std::abs(v)<1e7)) return false;
        const double length2=XY{a[0]-b[0],a[1]-b[1]}.square();
        if (length2<1e-12 || length2>1000*1000) return false;
        for (int x=cell(std::min(a[0],b[0]));x<=cell(std::max(a[0],b[0]));++x)
            for (int y=cell(std::min(a[1],b[1]));y<=cell(std::max(a[1],b[1]));++y) {
                if (++refs>400000) return false;
                cells[{x,y}].push_back(static_cast<std::uint32_t>(i));
            }
    }
    cells_=std::move(cells);
    walls_=std::move(walls);
    return true;
}

bool Fences::clear(const TruckPose& p,double radius) const noexcept {
    if (!(radius>0 && radius<10 && std::abs(p.x)<1e7 && std::abs(p.y)<1e7 && std::abs(p.z)<1e7))
        return false;
    for (int x=cell(p.x-radius);x<=cell(p.x+radius);++x)
        for (int y=cell(p.y-radius);y<=cell(p.y+radius);++y) {
            const auto group=cells_.find({x,y});
            if (group==cells_.end()) continue;
            for (auto i:group->second) {
                const auto& wall=walls_[i];
                const XY a{wall.a[0],wall.a[1]}, b{wall.b[0],wall.b[1]};
                const auto along=b-a;
                const auto u=std::clamp((xy(p)-a).dot(along)/along.square(),0.,1.);
                if (std::abs(p.z-wall.a[2]-u*(wall.b[2]-wall.a[2]))<=2.5 &&
                    (xy(p)-a-along*u).square()<radius*radius) return false;
            }
        }
    return true;
}

Contact Fences::earliest(const Motion& m) const noexcept {
    Contact hit;
    Hull hull(m),trailer(m);
    if (m.rear) trailer.tail(m.rear);
    const auto& a=m.from;
    const auto& b=m.to;
    const auto reach=m.reach();
    for (int x=cell(std::min(a.x,b.x)-reach);x<=cell(std::max(a.x,b.x)+reach);++x)
        for (int y=cell(std::min(a.y,b.y)-reach);y<=cell(std::max(a.y,b.y)+reach);++y) {
            const auto found=cells_.find({x,y});
            if (found==cells_.end()) continue;
            for (const auto i:found->second) {
                const auto& w=walls_[i];
                if (std::max(a.x,b.x)+reach<std::min(w.a[0],w.b[0]) ||
                    std::min(a.x,b.x)-reach>std::max(w.a[0],w.b[0]) ||
                    std::max(a.y,b.y)+reach<std::min(w.a[1],w.b[1]) ||
                    std::min(a.y,b.y)-reach>std::max(w.a[1],w.b[1])) continue;
                const auto check=[&](const Hull& part,bool rear) {
                    for (int j=0;j<part.count;++j) {
                        const Sweep s{part.start+part.back*j,part.step+part.turn*j,part.radius,part.z,part.dz};
                        const auto previous=hit;
                        s.segment(hit,w);
                        if (hit && (hit.time!=previous.time || hit.impulse!=previous.impulse))
                            hit.rear_a=rear;
                    }
                };
                check(hull,false);
                if (m.rear) check(trailer,true);
            }
        }
    return hit;
}

Contact Fences::resolve(Motion& m) const noexcept {
    if (walls_.empty() || !valid(m)) return {};
    Motion part=m;
    Contact strongest;
    double remaining=1;
    for (int i=0;i<3 && remaining>1e-9;++i) {
        auto hit=earliest(part);
        if (!hit) break;
        // An immovable wall absorbs normal motion. Keep the tangential
        // remainder and sweep it again, including corners in this same tick.
        const auto centre=at(part,hit.time);
        const auto n=XY{hit.nx,hit.ny};
        const auto rest=xy(part.to)-xy(centre);
        const auto slide=rest-n*std::min(0.,rest.dot(n));
        hit.impulse*=m.mass/remaining;
        remaining*=1-hit.time;
        hit.time=1-remaining;
        if (hit.impulse>strongest.impulse) strongest=hit;
        if (part.rear) {
            auto& start=part.rear.from;
            const auto& end=part.rear.to;
            const auto t=remaining;
            start.x=end.x+(m.rear.from.x-end.x)*t;
            start.y=end.y+(m.rear.from.y-end.y)*t;
            start.z=end.z+(m.rear.from.z-end.z)*t;
            start.yaw=end.yaw+std::remainder(m.rear.from.yaw-end.yaw,6.283185307179586)*t;
        }
        part.from=centre;
        part.to=centre;
        part.to.yaw_rate=0;
        if (i<2) {
            part.to.x+=slide.x;
            part.to.y+=slide.y;
        }
        const auto cosine=axis(centre).dot(n);
        if (m.speed*cosine<0) m.speed*=std::sqrt(std::max(0.,1-cosine*cosine));
        if (std::abs(m.speed)<.00001 || i==2) m.speed=0;
    }
    m.to=part.to;
    return strongest;
}

Contact collide(Motion& a,Motion& b) noexcept {
    if (!valid(a) || !valid(b)) return {};
    const auto delta=xy(a.to)-xy(a.from)-(xy(b.to)-xy(b.from));
    const auto reach=a.reach()+b.reach()+std::abs(delta.x)+std::abs(delta.y);
    if ((xy(a.from)-xy(b.from)).square()>reach*reach) return {};
    // All four part pairs compete for a single impulse for this pair of
    // drivers. Equal time and closing speed favour the cab at the joint.
    Contact hit;
    const auto sweep=[&](const Hull& left,const Hull& right,bool rear_a,bool rear_b) {
        const auto relative=left.step-right.step;
        for (int i=0;i<left.count;++i) for (int j=0;j<right.count;++j) {
            const Sweep s{left.start+left.back*i-right.start-right.back*j,
                          relative+left.turn*i-right.turn*j,left.radius+right.radius,
                          left.z-right.z,left.dz-right.dz};
            Contact candidate;
            s.end(candidate,{},0);
            if (!candidate || candidate.time>hit.time ||
                (candidate.time==hit.time && candidate.impulse<=hit.impulse)) continue;
            hit=candidate;
            hit.rear_a=rear_a;
            hit.rear_b=rear_b;
            const auto point=left.start+left.back*i+(left.step+left.turn*i)*hit.time-
                             XY{hit.nx,hit.ny}*left.radius;
            hit.x=point.x;
            hit.y=point.y;
        }
    };
    const Hull left(a),right(b);
    sweep(left,right,false,false);
    if (a.rear || b.rear) {
        auto trailer_a=left,trailer_b=right;
        if (a.rear) { trailer_a.tail(a.rear); sweep(trailer_a,right,true,false); }
        if (b.rear) { trailer_b.tail(b.rear); sweep(left,trailer_b,false,true); }
        if (a.rear && b.rear) sweep(trailer_a,trailer_b,true,true);
    }
    if (!hit) return {};
    // The sweep includes lane reprojection and the rotating ends of the
    // chassis. These displacements locate the contact but cannot supply
    // longitudinal kinetic energy. Bound the inelastic impulse by the real
    // relative velocity in the same frame used to apply the reaction.
    const XY normal{hit.nx,hit.ny};
    const auto closing=(axis(b.to)*b.speed-axis(a.to)*a.speed).dot(normal);
    if (!(closing>0)) return {};
    hit.impulse=std::min(hit.impulse,closing)/(1/a.mass+1/b.mass);
    const auto apply=[&](Motion& m,double sign) {
        const auto dv=XY{hit.nx,hit.ny}*(sign*hit.impulse/m.mass);
        m.speed+=dv.dot(axis(m.to));
        // A rotating trailer may stay in contact for many ticks. Trig
        // roundoff in the projected speed feeds the next sweep and the
        // exact RHTC bytes. Use a 1 nm/s grid at the impulse boundary.
        if (hit.rear_a || hit.rear_b) {
            m.speed=std::round(m.speed*1.e9)/1.e9;
            if (m.speed==0.) m.speed=0.; // canonical positive zero
        }
        m.to.x+=dv.x*(1-hit.time)/model::hz;
        m.to.y+=dv.y*(1-hit.time)/model::hz;
    };
    apply(a,1);
    apply(b,-1);
    return hit;
}
} // namespace reht2::sim
