#include <reht2/sim/wheels.hpp>
#include <reht2/sim/roam.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

std::optional<SurfaceResponse> surface(const Grip& table,Tyre type,const Ground& g,
                                       double remaining,double along,double across) noexcept {
    if (type>Tyre::dirt || g.kind>=14 || !(remaining>=0 && remaining<=1 &&
        std::abs(along)<=10000 && std::abs(across)<=10000)) return {};
    if (!(g.moisture>=0 && g.moisture<=1)) return {};
    const auto saturation=g.wet ? 1. : g.moisture;
    const unsigned dry=2*static_cast<unsigned>(type);
    const unsigned row=dry+static_cast<unsigned>(saturation>=1.);
    const auto k=g.kind;
    double load=.01;
    double a=.5,b=.3;
    if (k) {
        a=table.limit[dry][k];
        b=table.limit[dry+1][k];
        load=std::abs(along)*table.longitudinal[k]+std::abs(across)*table.transverse[k];
        if (g.custom) {
            a=b=g.coefficient;
            load=g.resistance;
            if (k==1 || k==5 || k==8) b*=.6;
        }
    }
    const double coefficient=saturation==0 ? a : saturation==1 ? b : a+(b-a)*saturation;
    if (!(coefficient>=0 && coefficient<=10 && load>=0 && load<=1e6)) return {};
    const double worn=type==Tyre::standard ? .6 : .8;
    return SurfaceResponse{1.4*coefficient*(worn+(1.-worn)*remaining),load,row};
}

namespace {
int cell(double x) noexcept { return static_cast<int>(std::floor(x/16.)); }
bool inside(double v) noexcept { return std::abs(v)<=1e6; }
constexpr double tau=6.283185307179586;
bool valid(const WheelRig& rig) noexcept {
    if (rig.count>8 || rig.count<rig.supports || (rig.supports!=2 && rig.supports!=4 && rig.supports!=6) ||
        !(rig.empty_kg>=1 && rig.empty_kg<=1e6)) return false;
    for (unsigned i=0;i<rig.count;++i) {
        const auto& w=rig.mounts[i];
        if (!(w.radius>.01 && w.radius<5 && w.travel>=.01 && w.travel<=4 &&
              std::abs(w.right)<10 && std::abs(w.forward)<30 && std::abs(w.up)<10)) return false;
    }
    if (rig.supports==2) return true;
    const double rear=rig.supports==4 ? rig.mounts[2].forward : (rig.mounts[2].forward+rig.mounts[4].forward)/2.;
    return rig.mounts[0].forward>0 && rear<0;
}
}

bool Pavement::build(std::vector<RoadFace> faces) {
    if (faces.empty() || faces.size()>500000 || !cells_.empty()) return false;
    decltype(cells_) cells;
    std::size_t refs=0;
    for (std::size_t i=0;i<faces.size();++i) {
        const auto& f=faces[i];
        if (f.material.kind>13) return false;
        int x0=62500,x1=-62500,y0=62500,y1=-62500;
        for (const auto& p:f.points) {
            if (!inside(p[0]) || !inside(p[1]) || !inside(p[2])) return false;
            x0=std::min(x0,cell(p[0])); x1=std::max(x1,cell(p[0]));
            y0=std::min(y0,cell(p[1])); y1=std::max(y1,cell(p[1]));
        }
        if (x1-x0>128 || y1-y0>128) return false;
        refs+=static_cast<unsigned>((x1-x0+1)*(y1-y0+1));
        if (refs>3000000) return false;
        for (int x=x0;x<=x1;++x) for (int y=y0;y<=y1;++y)
            cells[{x,y}].push_back(static_cast<std::uint32_t>(i));
    }
    faces_=std::move(faces);
    cells_=std::move(cells);
    return true;
}

std::optional<Support> Pavement::at(double x,double y,double z) const noexcept {
    if (!inside(x) || !inside(y) || !inside(z)) return {};
    const auto list=cells_.find({cell(x),cell(y)});
    if (list==cells_.end()) return {};
    std::optional<Support> result;
    double nearest=6.;
    for (const auto id:list->second) {
        const auto& f=faces_[id];
        const auto& a=f.points[0];
        const auto& b=f.points[1];
        const auto& c=f.points[2];
        const double u=b[0]-a[0],v=b[1]-a[1],s=c[0]-a[0],t=c[1]-a[1];
        const auto det=u*t-v*s;
        if (std::abs(det)<1e-8) continue;
        const auto j=((x-a[0])*t-(y-a[1])*s)/det;
        const auto k=(u*(y-a[1])-v*(x-a[0]))/det;
        if (j< -1e-7 || k< -1e-7 || j+k>1.0000001) continue;
        const auto h=a[2]+j*(b[2]-a[2])+k*(c[2]-a[2]);
        const auto distance=std::abs(h-z);
        if (distance<nearest) {
            nearest=distance;
            result=Support{f.material,h};
        }
    }
    return result;
}

std::optional<WheelFrame> resolve_wheels(const WheelRig& rig,const Grip& table,const Patch& patch,
                                         const ContactRequest& c,BodyMotion& motion,TimeProfile time) noexcept {
    if (!valid(rig) || !time.valid() || !(c.mass>=rig.empty_kg && c.mass<=1e6 &&
          c.normal>=0 && c.normal<=50 && std::abs(c.speed)<=1000 && std::abs(c.thrust)<=1e9 &&
          c.brake>=0 && c.brake<=1e9 && std::abs(c.steer)<=1 && std::abs(c.yaw_rate)<=4 &&
          c.wear_left>=0 && c.wear_left<=1) || c.tyres>Tyre::dirt) return {};
    for (const double value:{motion.lift,motion.rise,motion.pitch,motion.nod,motion.roll,motion.rock})
        if (!std::isfinite(value)) return {};
    const auto dt=1./time.denominator;
    const unsigned n=rig.supports;
    const double back=n==6 ? .5*(rig.mounts[2].forward+rig.mounts[4].forward) : rig.mounts[2].forward;
    const double base=n==2 ? 1. : rig.mounts[0].forward-back;
    const auto front=n==2 ? 1. : -back/base;
    // The payload acts over the rear axles. Share a tandem pair about its midpoint.
    const auto front_mass=rig.empty_kg*front;
    WheelFrame f;
    f.count=rig.count;
    auto next=motion;
    std::array<double,8> nominal{};
    double total=0,pitch=0,roll=0,drive=.01,braked=0;
    for (unsigned i=0;i<n;++i) {
        const auto& m=rig.mounts[i];
        const double mass=n==2 ? c.mass/2 : i<2 ? front_mass*.5 : (c.mass-front_mass)/(n-2);
        nominal[i]=mass*c.normal;
        if (m.braked) braked+=nominal[i];
        auto& w=f.wheel[i];
        if (!patch[i]) continue;
        const auto& p=*patch[i];
        if (!inside(p.height)) return {};
        w.kind=p.ground.kind;
        // Deflection is measured from the equilibrium length, not from the
        // origin of the B3D frame. A spring cannot pull on the ground.
        const auto length=m.travel*4./3.;
        const auto rest=length-.75*m.travel;
        const auto offset=motion.lift+m.forward*motion.pitch+m.right*motion.roll;
        const auto speed=motion.rise+m.forward*motion.nod+m.right*motion.rock;
        const auto deflection=rest+p.height-offset;
        if (!(std::abs(offset)<500 && std::abs(speed)<10000)) return {};
        w.compression=std::clamp(deflection,0.,length);
        if (deflection<=0) continue;
        const double stiffness=nominal[i]/(rest*(1.+rest/length));
        const double spring=stiffness*w.compression*(1.+w.compression/length);
        const double damping=1.2*std::sqrt(stiffness*mass)*speed;
        w.load=std::clamp(spring-damping,0.,nominal[i]*4);
        w.supported=w.load>0;
        if (!w.supported) continue;
        f.support|=1u<<i;
        const auto slip=c.yaw_rate*m.forward-(m.steered ? c.speed*std::tan(c.steer) : 0.);
        const auto g=surface(table,c.tyres,p.ground,c.wear_left,c.speed,slip);
        if (!g) return {};
        w.limit=w.load*g->friction;
        if (m.driven) drive+=w.limit;
        // Speed-shaped rolling loss, with the local material work term.
        const auto v=std::abs(c.speed);
        f.rolling+=w.load*.05*v/(20.+v)*(v+6.)/(v+3.)*g->roughness/std::max(.01,.1*v);
        total+=w.load;
    }
    for (unsigned i=0;i<n;++i) {
        const auto& m=rig.mounts[i];
        auto& w=f.wheel[i];
        pitch+=(w.load-nominal[i])*m.forward;
        roll+=(w.load-nominal[i])*m.right;
        if (!w.supported) continue;
        const auto propulsion=m.driven ? (drive==.01 ? c.thrust : c.thrust*w.limit/drive) : 0.;
        const auto stop=m.braked && braked>0 ? c.brake*nominal[i]/braked : 0.;
        double request=propulsion-stop;
        if (std::abs(request)>w.limit) {
            const bool brake=request<0;
            if (c.assist && w.limit>0) {
                if (brake) f.abs|=1u<<i;
                else f.traction|=1u<<i;
                request=std::copysign((brake ? .9 : .81)*w.limit,request);
            } else if (brake && std::abs(c.speed)>1.) {
                w.locked=true;
                f.locked|=1u<<i;
            } else if (!brake) {
                w.spinning=true;
                f.spinning|=1u<<i;
            }
        }
        w.force=std::clamp(request,-w.limit,w.limit);
        // Locked tyres lose directional control, overspeeding driven tyres
        // retain one tenth of the side force.
        w.side=w.locked ? 0. : w.spinning ? .1*w.limit :
               std::sqrt(std::max(0.,w.limit*w.limit-w.force*w.force));
        // Contact forces act at road level, below the centre of mass.
        // Positive pitch raises the nose. A left turn loads the right side.
        const auto arm=std::max(0.,m.radius-m.up);
        pitch+=(c.speed<0 ? -w.force : w.force)*arm;
        roll-=std::clamp(c.speed*c.yaw_rate*nominal[i]/std::max(.01,c.normal),-w.side,w.side)*arm;
        f.lateral+=w.side;
        f.acceleration+=w.force;
    }
    for (unsigned i=0;i<rig.count;++i) {
        const auto& m=rig.mounts[i];
        auto& w=f.wheel[i];
        w.steer=m.steered ? c.steer : 0.;
        w.radians_s=w.locked ? 0 : (c.speed+c.yaw_rate*m.right)/m.radius;
        if (i<n && !w.supported) {
            // With the hub in the air there is no rolling constraint.
            // Retain angular speed until braking or the next contact.
            w.radians_s=m.braked && c.brake>0 ? 0. : motion.omega[i];
        }
        if (w.spinning) w.radians_s+=std::copysign(std::min(100.,std::abs(c.thrust)/c.mass),c.speed);
        if (!std::isfinite(motion.rotation[i]) || !std::isfinite(w.radians_s)) return {};
        next.omega[i]=w.radians_s;
        w.angle=next.rotation[i]=std::remainder(motion.rotation[i]+dt*w.radians_s,tau);
    }
    f.lateral/=c.mass;
    f.acceleration/=c.mass;
    f.rolling/=c.mass;
    const auto axis=[dt](double force,double inertia,double& velocity,double& position,double limit) {
        velocity=std::clamp(velocity+dt*force/inertia,-10.,10.);
        position+=dt*velocity;
        if (std::abs(position)>limit) { position=std::copysign(limit,position); velocity=0; }
    };
    axis(total-c.mass*c.normal,c.mass,next.rise,next.lift,2.);
    if (n>2) {
        axis(pitch,c.mass*std::max(1.,base*base*.25),next.nod,next.pitch,.35);
        axis(roll,c.mass*std::max(.5,rig.mounts[0].right*rig.mounts[0].right),next.rock,next.roll,.35);
    }
    motion=next;
    return f;
}

namespace {
template<std::size_t N>
double filtered(const std::array<double,N>& ring,const std::array<double,N>& weights,
                unsigned cursor,unsigned count,double sample) noexcept {
    double sum=sample,total=1.;
    auto next=cursor%N;
    for (unsigned i=1;i<N && i<=count;++i) {
        next=next ? next-1 : N-1;
        sum+=weights[i]*ring[next];
        total+=weights[i];
    }
    return sum/total;
}
} // namespace

double DriveHistory::revs(double sample) const noexcept {
    static const auto window=[]{
        std::array<double,84> weights{};
        for (unsigned i=0;i<weights.size();++i)
            weights[i]=.5+.5*std::cos(3.141592653589793*i/weights.size());
        return weights;
    }();
    return filtered(engine,window,cursor,count,sample);
}
double DriveHistory::pull(double sample,int sign) const noexcept {
    static const auto window=[]{
        std::array<double,60> weights{};
        for (unsigned i=0;i<weights.size();++i) {
            const double x=double(i)/weights.size();
            weights[i]=1.-x*x;
        }
        return weights;
    }();
    return sign && (!direction || direction==sign) ? filtered(axle,window,cursor,count,sample) : sample;
}
void DriveHistory::record(double rev,double thrust,int sign) noexcept {
    // An open clutch or a reversal releases the shaft. Never carry the
    // previous gear's wheel force through neutral into the new ratio.
    if (direction && sign!=direction) axle.fill(0.);
    direction=sign;
    engine[cursor%engine.size()]=rev;
    axle[cursor%axle.size()]=thrust;
    cursor=(cursor+1)%420; // least common multiple of both ring lengths
    if (count<engine.size()) ++count;
}

bool RunningGear::prepare(WheelRig r,Grip table,std::vector<RoadFace> faces,bool wet) {
    if (!valid(r) || r.supports<4 || !terrain_.build(std::move(faces))) return false;
    history_={};
    grip_=table;
    rig_=r;
    wet_=wet;
    moisture_=0;
    return true;
}

bool RunningGear::prepare_world(WheelRig r,Grip table,bool wet) {
    if (!valid(r) || r.supports<4) return false;
    history_={};
    rig_=r; grip_=table; wet_=wet; moisture_=0;
    return true;
}

void RunningGear::sample_world(const TruckPose& p,double grade,const RoadWindow& road,unsigned region) noexcept {
    steer_=p.wheel; yaw_rate_=p.yaw_rate;
    missing_=0; rear_mass_=0; rear_frame_={}; patch_={};
    const auto c=std::cos(p.yaw),s=std::sin(p.yaw);
    const auto centre=footing(road,region,{p.x,p.y,p.z});
    const double base=centre && std::abs(centre->z-p.z)<.55 ? centre->z : p.z;
    for (unsigned i=0;i<rig_.supports;++i) {
        const auto& m=rig_.mounts[i];
        const double x=m.forward+rig_.centre[1],y=m.right+rig_.centre[0];
        const auto z=base+grade*x;
        auto at=footing(road,region,{p.x+c*x+s*y,p.y+s*x-c*y,z});
        if (!at || std::abs(at->z-z)>.65) { missing_|=1u<<i; continue; }
        Ground surface{};
        surface.kind=at->material; surface.wet=wet_; surface.moisture=moisture_;
        patch_[i]=Support{surface,at->z-z};
    }
}

void RunningGear::sample(const TruckPose& p,double grade) noexcept {
    steer_=p.wheel;
    yaw_rate_=p.yaw_rate;
    missing_=footprint(rig_,p,grade,patch_);
    rear_mass_=0;
    rear_frame_={};
}

bool RunningGear::couple(const WheelRig& r,const TruckPose& p,double grade,double mass,
                         double speed,double share) noexcept {
    if (!valid(r) || r.supports!=2 || !(mass>=1 && mass<1e6 && share>0 && share<1)) return false;
    rear_=r;
    // The saddle carries the remainder, so only the axle reaction is
    // supported by these tyres. The free trailer has no driven wheels.
    rear_.empty_kg=std::min(mass,rear_.empty_kg);
    for (auto& m:rear_.mounts) m.driven=m.steered=false;
    rear_missing_=footprint(rear_,p,grade,rear_patch_);
    rear_mass_=mass; rear_speed_=speed; rear_brake_=share;
    return true;
}

unsigned RunningGear::footprint(const WheelRig& rig,const TruckPose& p,double grade,Patch& patch) const noexcept {
    unsigned missing=0;
    const auto c=std::cos(p.yaw),s=std::sin(p.yaw);
    // The WAY pose is the cab anchor. Remove common height and road grade
    // before applying local bumps to the suspension.
    const auto centre=terrain_.at(p.x,p.y,p.z);
    const auto base=centre ? centre->height : p.z;
    for (unsigned i=0;i<rig.supports;++i) {
        const auto& m=rig.mounts[i];
        const auto x=m.forward+rig.centre[1],y=m.right+rig.centre[0];
        const auto z=base+grade*x;
        auto at=terrain_.at(p.x+c*x+s*y,p.y+s*x-c*y,z);
        if (!at) {
            // Missing hit meshes occur at WAY seams. Keep a separate counter
            // and fall back to the local WAY plane with the default material.
            missing|=1u<<i;
            at=Support{{},z};
        }
        at->ground.wet=wet_;
        at->ground.moisture=moisture_;
        at->height-=z;
        patch[i]=at;
    }
    return missing;
}

bool RunningGear::step(ContactRequest request,TimeProfile time) noexcept {
    request.steer=steer_;
    request.yaw_rate=yaw_rate_;
    if (rear_mass_>0) {
        auto trailer=request;
        trailer.mass=rear_mass_;
        trailer.speed=rear_speed_;
        trailer.brake*=rear_brake_;
        trailer.thrust=trailer.steer=trailer.yaw_rate=0.;
        request.mass-=trailer.mass;
        request.brake-=trailer.brake;
        auto a=motion_,b=rear_motion_;
        const auto front=resolve_wheels(rig_,grip_,patch_,request,a,time);
        const auto back=resolve_wheels(rear_,grip_,rear_patch_,trailer,b,time);
        if (!front || !back) return false;
        motion_=a; rear_motion_=b;
        frame_=*front; rear_frame_=*back;
        frame_.missing=missing_; rear_frame_.missing=rear_missing_;
        auto total=[&](double x,double y) {
            return (x*request.mass+y*trailer.mass)/(request.mass+trailer.mass);
        };
        frame_.acceleration=total(front->acceleration,back->acceleration);
        frame_.rolling=total(front->rolling,back->rolling);
        frame_.lateral=total(front->lateral,back->lateral);
        return true;
    }
    auto result=resolve_wheels(rig_,grip_,patch_,request,motion_,time);
    if (!result) return false;
    frame_=*result;
    frame_.missing=missing_;
    return true;
}
} // namespace reht2::sim
