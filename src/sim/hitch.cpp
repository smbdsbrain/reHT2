#include <reht2/sim/hitch.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double pi=3.14159265358979323846;
double turn(double x) noexcept { return std::remainder(x,2*pi); }
bool valid(const TruckPose& p) noexcept {
    return std::abs(p.x)<1.e7 && std::abs(p.y)<1.e7 && std::abs(p.z)<1.e6 &&
           std::abs(p.yaw)<=4 && std::abs(p.yaw_rate)<=10 && std::abs(p.wheel)<1;
}
double distance(const Location& a,const Location& b) noexcept {
    return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
}
void align(TruckPose& p,LinkPoint h,const Location& target) noexcept {
    const auto q=hitch_point(p,h);
    p.x+=target[0]-q[0];
    p.y+=target[1]-q[1];
    p.z+=target[2]-q[2];
}
double height(const WheelRig& r) {
    return r.mounts[0].radius-r.mounts[0].up-r.centre[2];
}
}

Location hitch_point(const TruckPose& p,LinkPoint mount) noexcept {
    const auto c=std::cos(p.yaw),s=std::sin(p.yaw);
    return {p.x+c*mount.forward+s*mount.right,p.y+s*mount.forward-c*mount.right,p.z+mount.height};
}

HitchResult hitch_check(const Coupling& link,const TruckPose& a,const TruckPose& b) noexcept {
    if (!valid(a) || !valid(b)) return HitchResult::unavailable;
    const auto p=hitch_point(a,link.saddle),q=hitch_point(b,link.pin);
    const auto gap=distance(p,q);
    if (!(gap*gap<=HitchLimits::gap_squared)) return HitchResult::too_far;
    if (!(std::abs(link.saddle.height-link.pin.height)<=HitchLimits::height)) return HitchResult::height;
    if (std::cos(a.yaw-b.yaw)<HitchLimits::cosine) return HitchResult::direction;
    return HitchResult::ready;
}

bool TankFire::ignite(unsigned tick,double strength,double up_z) noexcept {
    if (lit || spent || !(std::abs(up_z)<=1) || !(strength>0 && strength<=1e5)) return false;
    const auto limit=(static_cast<float>(up_z)<tilt ? tipped : normal)*.3f;
    if (static_cast<float>(strength)<=limit) return false;
    lit=true;
    start=tick;
    // Local stream so effects don't perturb the dispatcher's choices.
    std::uint32_t seed=tick;
    auto draw=[&] {
        seed=214013u*seed+2531011u;
        return static_cast<int>((seed>>16)&32767u);
    };
    for (unsigned i=0;i<bursts;++i) {
        const auto first=draw();
        const auto time=i*spacing+(draw()-first)*scatter/32767;
        at[i]=time<0 ? 0u : static_cast<unsigned>(time*hz)+1;
    }
    advance(tick);
    return true;
}

void TankFire::advance(unsigned tick) noexcept {
    if (!lit) return;
    const auto age=tick-start;
    if (age>0x7fffffffu) return; // earlier clock, except for a genuine 32-bit wrap
    while (flashes<bursts && age>=at[flashes]) ++flashes;
    while (kicks<flashes && age>=at[kicks]+4) ++kicks;
    cluster=age>3*hz;
    if (age>=at.back()+static_cast<unsigned>(tail*hz)) {
        cluster=lit=false;
        spent=true;
    }
}

void Train::restore_fire(std::uint64_t ignition,std::uint64_t now,bool local_clock) noexcept {
    if (!tanker() || !ignition || now<ignition || fire_.spent) return;
    if (!fire_.lit) fire_.ignite(static_cast<unsigned>(ignition),TankFire::normal,1.);
    if (now-ignition>60*hz) {
        fire_.flashes=fire_.kicks=TankFire::bursts;
        fire_.lit=fire_.cluster=false;
        fire_.spent=true;
    } else fire_.advance(static_cast<unsigned>(now));
    if (local_clock) fire_.start-=static_cast<unsigned>(now);
}

double Train::heat_distance2(const TruckPose& cab) const noexcept {
    const auto d=distance(hitch_point(cab,cab_heat_),hitch_point(pose_,tank_heat_));
    return d*d;
}

bool offered_together(const Variant& car,const Variant& trailer) noexcept {
    return car.kind==VehicleKind::tractor && trailer.kind==VehicleKind::semitrailer &&
           std::find(car.trailers.begin(),car.trailers.end(),trailer.id)!=car.trailers.end();
}

bool remove_abandoned(std::uint64_t elapsed,double distance_m,bool loaded) noexcept {
    return !loaded && elapsed>HitchLimits::empty_seconds*hz && distance_m>HitchLimits::empty_metres;
}

std::optional<Train> Train::make(const VehicleSpec& a,const VehicleSpec& b,
                                  const WheelRig& front,const WheelRig& rear) {
    if (a.body!=Body::none || a.trailer_type_raw || b.body!=Body::none ||
        !b.trailer_type_raw || b.trailer_type_raw>3 || a.slot==b.slot ||
        front.slot!=a.slot || rear.slot!=b.slot || front.empty_kg!=a.mass_kg || rear.empty_kg!=b.mass_kg ||
        (front.supports!=4 && front.supports!=6) || rear.supports!=2 ||
        !(a.mass_kg>0 && a.mass_kg<=1e5 && b.mass_kg>0 && b.mass_kg<=1e5 &&
          a.capacity.kg>0 && a.capacity.kg<=1e5 && b.capacity.m3>0 && b.capacity.m3<=1e4 &&
          b.brake_power_raw>0 && b.brake_power_raw<=1e8)) return {};
    const auto& f=front.saddle;
    const auto& r=rear.pin;
    Coupling h;
    h.saddle={f[0],f[1],height(front)+f[2]};
    h.pin={r[0],r[1]+front.pin_shift,height(rear)+r[2]};
    h.axle=rear.centre[1]+.5*(rear.mounts[0].forward+rear.mounts[1].forward);
    // Static moment around the supporting axle. The tractor's offset
    // changes the joint position, not the trailer's nominal load table.
    if (!(h.axle<rear.centre[1] && rear.centre[1]<r[1] && h.pin.forward>h.axle+.25 &&
          h.axle>=-30 && h.pin.forward<=30 && std::abs(h.saddle.forward)<=30 &&
          std::abs(f[0])<10 && std::abs(r[0])<10 && h.saddle.height>=0 && h.saddle.height<10 &&
          h.pin.height>=0 && h.pin.height<10)) return {};
    h.saddle_fraction=(rear.centre[1]-h.axle)/(r[1]-h.axle);
    Train train;
    train.tractor_=a;
    train.trailer_=b;
    train.rear_=rear;
    train.cab_heat_={front.heat[0],front.heat[1],front.heat[2]+height(front)};
    train.tank_heat_={rear.heat[0],rear.heat[1],rear.heat[2]+height(rear)};
    train.link_=h;
    return train;
}

VehicleSpec combined_spec(VehicleSpec v,const VehicleSpec& trailer) {
    v.body=Body::truck;
    v.attached=trailer.trailer_type_raw==3 ? TrailerBody::tanker : TrailerBody::general;
    v.capacity.m3=trailer.capacity.m3;
    v.mass_kg+=trailer.mass_kg;
    v.brake_power_raw+=trailer.brake_power_raw;
    return v;
}

VehicleSpec Train::combined() const { return combined_spec(tractor_,trailer_); }

AxleMass Train::mass(double cargo) const noexcept {
    const auto towed=trailer_.mass_kg+cargo;
    const auto load=attached() ? link_.saddle_fraction*towed : 0.;
    return {load,tractor_.mass_kg+load,towed-load};
}

TruckPose Train::aligned(const TruckPose& cab) const noexcept {
    TruckPose p{};
    p.yaw=cab.yaw;
    align(p,link_.pin,hitch_point(cab,link_.saddle));
    return p;
}

bool Train::seat(const TruckPose& cab,double speed,std::optional<double> articulation) noexcept {
    const auto angle=articulation.value_or(angle_);
    if (!attached() || !valid(cab) || !(std::abs(speed)<=1000 && std::abs(angle)<=HitchLimits::yaw)) return false;
    angle_=angle;
    pose_.yaw=turn(cab.yaw-angle_);
    align(pose_,link_.pin,hitch_point(cab,link_.saddle));
    speed_=speed*std::cos(angle_);
    return true;
}

bool Train::follow(const TruckPose& cab,TruckPose& next) const noexcept {
    const auto joint=hitch_point(cab,link_.saddle);
    if (distance(joint,hitch_point(pose_,link_.pin))>HitchLimits::separation) return false;
    // Roll the rear axle along its own heading. Collision prediction and
    // the committed wheel position must use the same kingpin constraint.
    const auto axle=hitch_point(pose_,{0,link_.axle,0});
    const auto dx=joint[0]-axle[0],dy=joint[1]-axle[1];
    const auto length=std::hypot(dx,dy);
    if (length<=std::abs(link_.pin.right)) return false;
    next=pose_;
    next.yaw=turn(std::atan2(dy,dx)+std::asin(link_.pin.right/length));
    if (std::abs(turn(cab.yaw-next.yaw))>HitchLimits::yaw) return false;
    next.yaw_rate=turn(next.yaw-pose_.yaw)*hz;
    align(next,link_.pin,joint);
    return true;
}

RearSweep Train::sweep(const Motion& m) const noexcept {
    TruckPose next;
    if (!attached() || !valid(m.from) || !valid(m.to) || !follow(m.to,next)) return {};
    const auto offset=[&](const TruckPose& cab,const TruckPose& p) {
        const auto centre=hitch_point(p,{0,link_.pin.forward,0});
        return RearSweep::End{centre[0]-cab.x,centre[1]-cab.y,p.z-cab.z,p.yaw};
    };
    return {offset(m.from,pose_),offset(m.to,next),link_.pin.forward-link_.axle};
}

bool Train::park(TruckPose p) {
    if (attached() || !valid(p)) return false;
    pose_=p;
    pose_.wheel=pose_.yaw_rate=speed_=angle_=0;
    last_=HitchResult::ready;
    released_.reset();
    parked_=true;
    return true;
}

const Train* Train::nearest(const TruckPose& p,const std::vector<Train>& yard) noexcept {
    const Train* best=nullptr;
    auto radius=HitchLimits::range;
    for (const auto& t:yard) if (t.parked_ && !t.attached()) {
        const auto d=std::hypot(t.pose_.x-p.x,t.pose_.y-p.y,t.pose_.z-p.z);
        if (d<radius) { best=&t; radius=d; }
    }
    return best;
}

bool Train::retire(std::uint32_t tick,const TruckPose& p,bool loaded) noexcept {
    if (!parked_ || attached() || !released_ || tick<*released_ || !valid(p)) return false;
    const auto d=std::hypot(pose_.x-p.x,pose_.y-p.y,pose_.z-p.z);
    if (!remove_abandoned(tick-*released_,d,loaded)) return false;
    parked_=false;
    released_.reset();
    last_=HitchResult::missing;
    return true;
}

HitchResult Train::connect(unsigned driver,const TruckPose& cab,double speed) {
    if (!parked_) return last_=HitchResult::missing;
    if (!driver || !(std::abs(speed)<=1000)) return last_=HitchResult::unavailable;
    if (attached()) return last_=HitchResult::occupied;
    if (std::hypot(pose_.x-cab.x,pose_.y-cab.y,pose_.z-cab.z)>=HitchLimits::range)
        return last_=HitchResult::missing;
    last_=hitch_check(link_,cab,pose_);
    if (last_!=HitchResult::ready) return last_;
    owner_=driver;
    released_.reset();
    align(pose_,link_.pin,hitch_point(cab,link_.saddle));
    angle_=turn(cab.yaw-pose_.yaw);
    speed_=speed*std::cos(angle_);
    return last_=HitchResult::connected;
}

HitchResult Train::disconnect(unsigned driver,std::uint32_t tick) {
    if (!attached()) return last_=HitchResult::missing;
    if (driver!=owner_) return last_=HitchResult::occupied;
    owner_=0;
    released_=tick;
    return last_=HitchResult::released;
}

unsigned Train::indicator(std::uint32_t tick) const noexcept {
    if (attached()) return 1;
    return released_ && tick>=*released_ && tick-*released_<=HitchLimits::lamp_ms*hz/1000 ? 2 : 0;
}

bool Train::step(TruckPose& cab,double& speed,std::uint32_t tick,double load,
                 const Fences* walls,double pitch,double roll) noexcept {
    if (!parked_ || !valid(cab) || !(std::abs(speed)<=1000 && load>=0 && load<=1e5 &&
        std::isfinite(pitch) && std::isfinite(roll))) return false;
    fire_.advance(tick);
    impact_=0;
    auto next=pose_;
    auto break_link=[&] {
        owner_=0;
        released_=tick;
        last_=HitchResult::broken;
        return true;
    };
    if (attached()) {
        if (std::abs(pitch)>HitchLimits::tilt || std::abs(roll)>HitchLimits::tilt ||
            !follow(cab,next)) return break_link();
        angle_=turn(cab.yaw-next.yaw);
        speed_=std::cos(next.yaw)*(next.x-pose_.x)*hz+std::sin(next.yaw)*(next.y-pose_.y)*hz;
    } else {
        // A released moving trailer retains its momentum and rolls down
        // under its own brakes. It no longer follows the tractor.
        speed_=std::copysign(std::max(0.,std::abs(speed_)-trailer_.brake_power_raw/(trailer_.mass_kg+load)/hz),speed_);
        next.x+=std::cos(next.yaw)*speed_/hz;
        next.y+=std::sin(next.yaw)*speed_/hz;
        next.yaw_rate=0;
    }
    if (walls && walls->size()) {
        // Sweep from the kingpin down to the physical axle. A standard
        // truck hull covers 6.4 m, so cover the back with a second hull.
        for (const double at:{link_.pin.forward,link_.axle+6.4}) {
            auto section=[&](TruckPose p) {
                p.x+=std::cos(p.yaw)*at; p.y+=std::sin(p.yaw)*at;
                return p;
            };
            const auto planned=section(next);
            Motion m{section(pose_),planned,trailer_.mass_kg+load,speed_,Body::truck};
            const auto hit=walls->resolve(m);
            if (!hit) continue;
            const auto dx=m.to.x-planned.x,dy=m.to.y-planned.y;
            next.x+=dx; next.y+=dy;
            speed_=m.speed;
            impact_=std::max(impact_,hit.impulse/m.mass);
            if (attached()) {
                cab.x+=dx; cab.y+=dy;
                speed=std::copysign(std::min(std::abs(speed),std::abs(m.speed)),speed);
            }
            ++contacts_;
        }
    }
    if (!valid(next) || !valid(cab) || !(std::abs(speed_)<=1000)) return false;
    pose_=next;
    if (impact_>0) strike(tick,impact_,std::cos(pitch)*std::cos(roll));
    return true;
}
} // namespace reht2::sim
