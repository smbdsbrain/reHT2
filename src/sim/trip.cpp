#include <reht2/sim/trip.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/sim/drive.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
namespace {
using namespace model;

constexpr double dt = 1.0/120, gravity = 9.81;
constexpr double stiffness = 90, damping = 14, sag = gravity/stiffness;

double distance2(double x, double y, const Barrier& wall) {
    const auto& a = wall[0];
    const auto& b = wall[1];
    const double dx = b.x-a.x, dy = b.y-a.y, length2 = dx*dx + dy*dy;
    const auto t = length2 > 0 ? std::clamp(((x-a.x)*dx+(y-a.y)*dy)/length2,0.,1.) : 0.;
    x -= a.x + dx*t;
    y -= a.y + dy*t;
    return x*x + y*y;
}

// Overlapping discs span the cab and rear. Bound the displacement per collision query.
bool blocked(const Passage& road, const TripState& from, const TripState& to) {
    const auto sweeps = 1 + static_cast<int>(std::abs(to.drive.speed_m_s)*dt/.20);
    for (int j = 1; j <= sweeps; ++j) {
        const double t = static_cast<double>(j)/sweeps;
        const double yaw = from.yaw+(to.yaw-from.yaw)*t;
        const double c = std::cos(yaw), s = std::sin(yaw);
        for (double offset : {-half_base,0.,half_base}) {
            const double x = from.x+(to.x-from.x)*t+offset*c;
            const double y = from.y+(to.y-from.y)*t+offset*s;
            for (const auto& zone : road.zones) if (zone) {
                for (const auto& wall : zone->walls) {
                    if (distance2(x,y,wall) < 1.05*1.05) return true;
                }
            }
        }
    }
    return false;
}

// Four independent vertical wheel probes. Pitch raises the nose, roll raises the left side.
// Spring rates are per quarter of the sprung mass. An extended wheel cannot pull the ground.
void probe(const Passage& road, double radius, TripState& s, bool integrate,const RoadLoad* freight=nullptr) {
    // Limit spring travel under overload. Pressure compensates static load
    // slowly, never chasing a kerb, extending an airborne strut or generating
    // ground contact. A dismounted kit vents its residual preload.
    constexpr double travel=.15, regulator=.04;
    const auto extra=freight ? std::min(travel,sag*freight->payload_ratio) : 0.;
    if (integrate && s.contacts==4) {
        const auto target=freight && freight->air_suspension ? extra : 0.;
        s.air_trim+=std::clamp(target-s.air_trim,-regulator*dt,regulator*dt);
    }
    // With no load the original springs retain their exact rate. The
    // pressure and the added sprung mass act on opposite sides of the axle.
    const auto effective=stiffness*((sag+s.air_trim)/(sag+extra));
    const auto c = std::cos(s.yaw), d = std::sin(s.yaw);
    s.contacts = 0;
    double up = -gravity, pitch = 0, roll = 0;
    for (unsigned i = 0; i < 4; ++i) {
        const auto x = wheel_x(i), y = wheel_y(i);

        const double mount = s.z + s.pitch*x + s.roll*y;
        const auto px=s.x+c*x-d*y,py=s.y+d*x+c*y;
        std::optional<double> floor;
        if (road.world) {
            if (auto hit=footing(*road.world,s.region,{px,py,mount-radius-ride})) {
                floor=hit->z;
                if (!s.contacts) s.surface=hit->material;
            }
        } else floor=height(road,px,py);
        const double extension = mount - radius - ride - sag;
        auto& w = s.wheels[i];
        // Damping follows the wheel's motion relative to the moving contact.
        // On a descent, vertical chassis velocity alone would lift every tyre.
        double surface_rate=0.;
        if (road.world && integrate && w.contact && floor)
            surface_rate=std::clamp((*floor-w.height)/dt,-5.,5.);
        w = {0,extension,false};
        if (!floor || *floor < extension) continue;
        ++s.contacts;
        w = {*floor-extension,*floor,true};
        const auto speed = s.vz + x*s.pitch_rate + y*s.roll_rate - surface_rate;
        const double load = std::clamp(effective*w.compression - damping*speed,0.,80.)*.25;
        up += load;
        pitch += load*x/(half_base*half_base);
        roll += load*y/(half_track*half_track);
    }
    if (integrate) {
        s.vz += up*dt;
        s.z += s.vz*dt;
        s.pitch_rate += pitch*dt;
        s.roll_rate += roll*dt;
        s.pitch += s.pitch_rate*dt;
        s.roll += s.roll_rate*dt;
    }
}

} // namespace

std::optional<double> height(const Passage& road, double x, double y) noexcept {
    const auto& zone = road.zones[road.side(x)];
    if (!zone) return std::nullopt;
    for (const auto& t : zone->floor) {
        const auto& a = t[0];
        const double bx = t[1].x-a.x, by = t[1].y-a.y, cx = t[2].x-a.x, cy = t[2].y-a.y;
        const double det = bx*cy-by*cx;
        if (std::abs(det) < 1e-10) continue;
        const double u = ((x-a.x)*cy-(y-a.y)*cx)/det;
        const double v = (bx*(y-a.y)-by*(x-a.x))/det;
        if (u >= -1e-8 && v >= -1e-8 && u+v <= 1+1e-8)
            return a.z+u*(t[1].z-a.z)+v*(t[2].z-a.z);
    }
    return std::nullopt;
}

std::optional<TripState> spawn(const VehicleSpec& spec, const Passage& road, Spawn start) noexcept {
    const auto drive = initial_drive(spec,{},start.speed_mm_s);
    if (!drive || !(std::abs(start.x) <= 1e6 && std::abs(start.y) <= 1e6 &&
                    std::abs(start.ground) <= 1e5 && std::abs(start.yaw) <= 100 &&
                    start.drop >= 0 && start.drop <= 10)) return std::nullopt;
    TripState s{};
    s.drive = *drive;
    s.x = start.x;
    s.y = start.y;
    s.z = start.ground + spec.wheel_radius_m + ride + start.drop;
    s.yaw = start.yaw;
    if (road.world) {
        if (road.world->cells.empty()) return std::nullopt;
        s.free_drive=true;
        s.region=road.world->cells.front().id;
        auto at=footing(*road.world,s.region,{s.x,s.y,start.ground});
        if (!at || std::abs(at->z-start.ground)>1.2) return std::nullopt;
        s.z+=at->z-start.ground;
        // Rest on an inclined road without dropping one axle on the first tick.
        const auto c=std::cos(s.yaw),d=std::sin(s.yaw);
        double slope=0,bank=0;
        unsigned supported=0;
        for (unsigned i=0;i<4;++i) {
            const double x=wheel_x(i),y=wheel_y(i);
            auto hit=footing(*road.world,s.region,{s.x+c*x-d*y,s.y+d*x+c*y,at->z});
            if (!hit || std::abs(hit->z-at->z)>.8) continue;
            slope+=(hit->z-at->z)/x;
            bank+=(hit->z-at->z)/y;
            ++supported;
        }
        if (supported==4) {
            s.pitch=std::clamp(slope*.25,-.45,.45);
            s.roll=std::clamp(bank*.25,-.45,.45);
        }
        if (contact(*road.world,s,s,false)) return std::nullopt;
    } else {
        s.region = road.side(s.x);
        const auto at_start = height(road,s.x,s.y);
        if (!at_start || std::abs(*at_start-start.ground) > .05 || blocked(road,s,s)) return std::nullopt;
    }
    probe(road,spec.wheel_radius_m,s,false);
    return s;
}

bool overturn(TripState& t,Body body,double lateral,const Strike* hit) noexcept {
    auto& r=t.tip;
    if (r.tipped() || !std::isfinite(lateral) || (!hit && !t.contacts)) return false;
    constexpr double side=1.5707963267948966;
    const double height=body==Body::car ? .63 : 1.32;
    const double arm=std::hypot(half_track,height);
    const double threshold=std::atan2(half_track,height);
    if (hit) {
        if (std::abs(hit->left)<.42 || hit->speed<2.) return false;
        const double share=std::abs(hit->left)/std::hypot(hit->along,hit->left);
        r.rate+=std::copysign(hit->speed*share*.26/arm,hit->left);
    } else {
        const auto angle=t.roll+r.angle;
        const auto load=lateral*height+gravity*height*std::sin(angle);
        const auto moment=gravity*half_track*std::cos(angle);
        const double torque=r.angle==0. && r.rate==0. ?
            load-std::clamp(load,-moment,moment) : load-std::copysign(moment,r.angle==0. ? r.rate : r.angle);
        r.rate+=dt*(torque/(arm*arm)-.8*r.rate);
        const auto next=r.angle+r.rate*dt;
        if (next*r.angle<0) { r={}; return false; }
        r.angle=next;
    }
    const double remaining=std::max(0.,threshold-std::abs(t.roll+r.angle));
    const double speed2=2.*gravity*(1.-std::cos(remaining))/arm;
    if (remaining>0 && (r.rate*r.rate<=speed2 || r.rate*(r.angle+t.roll)<0.)) return false;
    if (std::abs(r.rate)<.001 && std::abs(r.angle)<.001) return false;
    const auto excessive=std::abs(lateral)>2.5*gravity || r.rate*r.rate-speed2>5.;
    r.limit=std::copysign(excessive ? 2.*side : side,r.rate);
    t.drive.ignition_off=true;
    t.drive.rpm=0.;
    t.drive.gear=1;
    t.drive.automatic_from=t.drive.target=t.drive.shift_left=0;
    t.contacts=0;
    for (auto& wheel:t.wheels) wheel.contact=false;
    t.events|=impact;
    return true;
}

bool reposition(const VehicleSpec& spec,const Passage& road,const TripState& before,TripState& after) noexcept {
    if (!road.world || !road.world->find(before.region)) return false;
    after.region=transit(*road.world->find(before.region),{before.x,before.y,before.z},{after.x,after.y,after.z});
    if (!road.world->find(after.region)) return false;
    after.events&=~std::uint32_t(crossed);
    if (after.region!=before.region) after.events|=crossed;
    if (!after.tip.tipped()) probe(road,spec.wheel_radius_m,after,false);
    return true;
}

bool step_trip(const VehicleSpec& spec, const Passage& road, TripInput input, TripState& s,
               const RoadLoad* freight,Strike* hit) noexcept {
    if (input.steer < -1000 || input.steer > 1000 || !input.pedals.valid() ||
        (road.world ? !road.world->find(s.region) : s.region > 1 || !road.zones[s.region]) || s.contacts > 4) return false;
    if (!(s.air_trim>=0 && s.air_trim<=.15) ||
        (freight && !(freight->payload_ratio>=0 && std::isfinite(freight->payload_ratio)))) return false;
    TripState next = s;
    next.braking = input.pedals.brake != 0;
    if (s.tip.tipped()) {
        auto& r=next.tip;
        const auto old=s.drive.speed_m_s;
        auto& d=next.drive;
        ++d.tick;
        d.events=next.events=0;
        d.ignition_off=true;
        d.rpm=0;
        d.speed_m_s=old-std::clamp(old,-.65*gravity*dt,.65*gravity*dt);
        const double ds=d.speed_m_s*dt;
        next.x+=ds*std::cos(s.yaw);
        next.y+=ds*std::sin(s.yaw);
        if (road.world ? contact(*road.world,s,next,true,hit) : blocked(road,s,next)) {
            next.x=s.x; next.y=s.y; d.speed_m_s=0.;
        } else {
            d.position_m+=ds;
            if (road.world) {
                next.region=transit(*road.world->find(s.region),{s.x,s.y,s.z},{next.x,next.y,next.z});
                if (!road.world->find(next.region)) return false;
                if (next.region!=s.region) next.events|=crossed;
            }
        }
        if (r.angle!=r.limit) {
            r.rate+=std::copysign(5.*dt,r.limit);
            r.angle+=r.rate*dt;
            if (std::abs(r.angle)>=std::abs(r.limit)) {
                r.angle=r.limit; r.rate=0;
                next.events|=impact;
                dent(next,{r.roof() ? 15. : 8.,0.,-r.limit});
            }
        }
        next.horn=input.horn;
        // The last steering angle is retained. The wheels no longer guide the slide.
        s=next;
        return true;
    }
    if (s.blocked_direction) {
        const int request = input.pedals.selector == Selector::drive ? 1 :
                            input.pedals.selector == Selector::reverse ? -1 : 0;
        if (request == -s.blocked_direction && input.pedals.throttle) next.blocked_direction = 0;
        else input.pedals.brake = 1000;
    }
    const double support = s.contacts*.25;
    if (freight) {
        auto effort=*freight;
        effort.grade=std::tan(s.pitch);
        effort.timed_automatic=true;
        if (!step_loaded(spec,{},input.pedals,effort,next.drive,support)) return false;
    } else if (!step_on_road(spec,{},input.pedals,support,-gravity*std::sin(s.pitch),next.drive)) return false;
    if (std::abs(next.drive.speed_m_s)>101) return false;
    const double ds = next.drive.position_m-s.drive.position_m;
    const double desired = .48 * input.steer/1000.;
    next.steering += std::clamp(desired-s.steering,-1.5*dt,1.5*dt);
    const double turn = support*ds*std::tan(next.steering)/(2*half_base);
    next.x += ds*std::cos(s.yaw+turn*.5)*std::cos(s.pitch);
    next.y += ds*std::sin(s.yaw+turn*.5)*std::cos(s.pitch);
    next.yaw += turn;
    next.events = 0;
    if (road.world ? contact(*road.world,s,next,true,hit) : blocked(road,s,next)) {
        next.x = s.x;
        next.y = s.y;
        next.yaw = s.yaw;
        next.drive.position_m = s.drive.position_m;
        next.drive.speed_m_s = 0;
        next.drive.rpm = next.drive.ignition_off ? 0. : .4*spec.peak_rev_s*60;
        next.drive.events &= model::shifted;
        next.blocked_direction = ds < 0 ? -1 : 1;
        if (s.drive.speed_m_s != 0) {
            next.drive.events |= stopped;
            next.events |= impact;
        }
    }
    if (road.world) {
        next.region=transit(*road.world->find(s.region),{s.x,s.y,s.z},{next.x,next.y,next.z});
        if (!road.world->find(next.region)) return false;
    } else {
        next.region = road.side(next.x);
        if (!road.zones[next.region]) return false;
    }
    if (next.region != s.region) next.events |= crossed;
    next.horn = input.horn;
    if (next.horn && !s.horn) next.events |= honked;
    probe(road,spec.wheel_radius_m,next,true,freight);
    if (freight && road.world && !(next.events&impact))
        overturn(next,spec.body,next.drive.speed_m_s*turn/dt);
    if (s.contacts && !next.contacts && !next.tip.tipped()) next.events |= airborne;
    if (!s.contacts && next.contacts) next.events |= landed;
    next.events |= next.drive.events;
    if (!std::isfinite(next.z) || !std::isfinite(next.yaw) || !std::isfinite(next.x) ||
        !std::isfinite(next.y) || !(std::abs(next.pitch) < 1 && std::abs(next.roll) < 1)) return false;
    s = next;
    return true;
}

} // namespace reht2::sim
