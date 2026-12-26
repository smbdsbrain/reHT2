#include <reht2/sim/traffic.hpp>
#include <reht2/sim/delivery.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr double seconds=3.;
constexpr auto blink=hz/2;
constexpr double clearance=15.;
constexpr double change=TrafficPath::lane_change;
constexpr double horizon=400.;

TruckPose left(TruckPose p,double side) {
    p.x-=side*std::sin(p.yaw);
    p.y+=side*std::cos(p.yaw);
    return p;
}

struct Gaps {
    bool free=true,back=true;
    // Use the ordinary right-hand lane as the reference even when the
    // observer is halfway across. Recheck the space for the whole return.
    void check(const TruckPose& base,double speed,double travel,double time,
               const TruckPose& cab,double pace,bool passing,bool leader) {
        const auto sight=traffic_sight(base,cab);
        const auto d=sight.forward;
        if (d< -std::max(70.,(pace-speed)*time+25.) || d>travel+time*pace+25.) return;
        if (std::abs(base.z-cab.z)>3.+std::abs(d)*.12) return;
        const double side=sight.lateral;
        const double ahead=std::cos(cab.yaw-base.yaw);
        const double v=pace*ahead;
        if (std::abs(side)<3.5 && d>=-clearance && d<=clearance) back=false;
        if (std::abs(side)<3.5 && d<0. && d+(v-speed)*3.5> -clearance) back=false;
        if (std::abs(side)<3.5 && d>0. && d+(v-speed)*3.5<clearance) back=false;
        if (leader) return;
        // Reserve both the passing lane and a place back in the convoy.
        // Oncoming traffic must clear the full sight distance, even if it
        // is on the far side of the centre line at the time of the signal.
        if (side< -4.-.08*std::abs(d) || side>13.+.08*std::abs(d)) return;
        if (d< -clearance && ahead>.7 && d+(v-speed)*time< -clearance && !passing) return;
        if (d< -clearance && ahead<0.) return;
        if (d>clearance && d+v*time>travel+clearance && !passing) return;
        free=false;
    }
};

// Predict the same longitudinal controls used by the stream. Drivers can
// complete a pass below cruise, provided the closing speed stays positive.
// Keep the leader at cruise and leave room for the entire return.
struct Prediction { double distance,time; };
Prediction forecast(const TrafficPath& path,const RoadCar& car,const RoadCar& lead,double gap) {
    constexpr double dt=.2;
    double v=car.speed,travel=0.,back=0.;
    const auto ahead=std::max(lead.speed,lead.cruise);
    for (unsigned i=0;i<100 && travel<horizon;++i) {
        const double t=i*dt;
        const double free=std::min(car.cruise,path.limit(car.station+travel));
        if (free<3.) break;
        double target=free;
        if (t<.5+.75*seconds)
            target=std::min(target,following_limit(lead.speed,gap,v,12.));
        v+=std::clamp(target-v,-5.5*dt,car.acceleration*dt);
        travel+=v*dt;
        gap+=(ahead-v)*dt;
        back=(t>=seconds+.5 && gap<= -clearance) ? back+dt : 0.;
        if (back>=seconds+.5) return {travel+8.,t+dt};
    }
    return {horizon+1.,0.};
}

void finish_pass(PassState& p,std::uint32_t tick,TrafficCounts& counts) {
    if (p.aborting) ++counts.pass_cancelled;
    else ++counts.pass_completed;
    p={};
    p.retry=tick+3*hz;
}
} // namespace

int PassState::signal() const noexcept {
    if (phase==PassPhase::signal_left || phase==PassPhase::moving_left) return 1;
    if (phase==PassPhase::signal_right || phase==PassPhase::moving_right) return -1;
    return 0;
}

double PassState::offset() const noexcept {
    return change*fraction*fraction*(3.-2.*fraction);
}

TruckPose PassState::shifted(TruckPose p) const noexcept {
    return left(p,offset());
}

PassBlock TrafficPath::pass_zone(const TrafficNetwork& map,double at,double distance,double pace,
                                 const Fences* walls) const {
    if (steps_.empty() || lane_.empty() || !(distance>0. && distance<=horizon && at>=base_ &&
        at+distance+12.<=length() && pace>=0. && pace<=28. && limit(at+distance)>0.)) return PassBlock::distance;
    const auto finish=at+distance;
    // Check short links too. A short ramp can lie entirely between samples.
    for (auto k=index(at);k<steps_.size() && steps_[k].begin<=finish+12.;++k) {
        const auto& step=steps_[k];
        const auto& p=step.entry;
        if (p.link>=map.links.size()) return PassBlock::distance;
        const auto& link=map.links[p.link];
        if (link.no_passing || (link.flags&0x50u) || link.width<10. || !link.legal(p.forward)) return PassBlock::markings;
        if ((p.forward ? link.junction_b : link.junction_a) && step.end<=finish+12.) return PassBlock::junction;
        const auto from=p.forward ? p.along : link.length()-p.along;
        if ((p.forward ? link.junction_a : link.junction_b) && at-step.begin+from<12.) return PassBlock::junction;
    }
    const auto start=cab(at);
    const auto slope=(cab(at+10.).z-start.z)/10.;
    for (double d=0.;;d=std::min(d+2.,distance)) {
        const auto pos=cab(at+d);
        if (std::cos(pos.yaw-start.yaw)<.94 || std::abs(pos.z-start.z-slope*d)>2.+d*.045)
            return PassBlock::bend;
        if (limit(at+d)+.1<pace) return PassBlock::speed;
        if (walls && walls->size()) {
            for (double off:{0.,change*.5,change})
                if (!walls->clear(left(pos,off),2.1)) return PassBlock::wall;
        }
        if (d==distance) return PassBlock::clear;
    }
}

void TrafficStream::plan_passes(std::vector<RoadCar>& cars,std::uint32_t tick,
                                const RoadUser* users,std::size_t count,const Fences* walls) {
    // All geometry and speeds come from the last committed tick. A reservation
    // already made this tick also blocks a second driver from claiming it.
    for (std::size_t i=0;i<cars.size();++i) {
        auto& car=cars[i];
        auto& p=car.pass;
        if (car.departure || car.patrol || car.gang || (car.recovery.active() && !p.active()) || car.queue.active() || !car.live() || !car.route || tick<p.retry) continue;
        const auto& path=paths_[i];
        const auto base=path.cab(car.station);
        const auto free=std::min(car.cruise,path.limit(car.station));
        const RoadCar* lead=nullptr;
        double gap=40.;
        if (!p.active()) {
            if (car.speed<3. || free<9. || yield_at_[i]<1e9 || work_limit(car.cab)<1e9) continue;
            for (const auto& other:cars) if (&car!=&other && other.physical() && other.route) {
                if (auto d=path.headway(car.station,*other.route); d && *d<gap) {
                    lead=&other;
                    gap=*d;
                }
            }
            if (!lead || gap<11. || lead->pass.active() || free<lead->speed+3. ||
                free<lead->cruise+2. || lead->speed+2.<lead->cruise) continue;
        } else {
            for (const auto& other:cars)
                if (other.physical() && other.revision==p.leader) lead=&other;
            gap=lead ? traffic_sight(base,lead->cab).forward : 0.;
        }
        double travel=p.end-car.station;
        double remaining=p.deadline-static_cast<double>(tick)/hz;
        if (!p.active()) {
            const auto future=forecast(path,car,*lead,gap);
            travel=future.distance;
            remaining=future.time;
            const auto reason=path.pass_zone(*map_,car.station,travel,lead->speed,walls);
            if (reason!=PassBlock::clear) {
                ++counts_.rejected[static_cast<std::size_t>(reason)];
                ++counts_.pass_blocked;
                p.retry=tick+hz;
                continue;
            }
        }
        Gaps gaps;
        const auto distance=std::max(travel,3.5*car.speed);
        const auto time=std::max(remaining,distance/std::max(3.,free));
        for (const auto& other:cars) if (&car!=&other && other.physical())
            gaps.check(base,car.speed,distance,time,other.cab,other.speed,other.pass.active() || other.queue.active(),&other==lead);
        for (std::size_t j=0;j<count;++j)
            gaps.check(base,car.speed,distance,time,users[j].cab,users[j].speed,false,false);
        if (!p.active()) {
            if (!gaps.free) {
                ++counts_.rejected[static_cast<std::size_t>(PassBlock::occupied)];
                ++counts_.pass_blocked;
                p.retry=tick+hz;
                continue;
            }
            p.phase=PassPhase::signal_left;
            p.since=tick;
            p.leader=lead->revision;
            p.end=car.station+travel;
            p.deadline=static_cast<double>(tick)/hz+remaining;
            ++counts_.pass_started;
            continue;
        }
        p.merge_clear=gaps.back;
        // A disappearing car or newly occupied lane cancels the attempt.
        // Never dive back into the truck beside us. If already ahead, gain
        // enough clearance to return in front instead of braking alongside.
        if (!lead || (gap>0. && (!gaps.free || free<lead->speed+1. ||
            yield_at_[i]<1e9 || travel<free*3.5 || tick-p.since>20*hz))) p.aborting=true;
        if (p.aborting && p.fraction==0.) {
            finish_pass(p,tick,counts_);
            continue;
        }
        if (p.phase==PassPhase::signal_right || p.phase==PassPhase::moving_right) continue;
        if (p.merge_clear && (p.aborting || (p.phase==PassPhase::alongside && gap< -clearance))) {
            p.phase=PassPhase::signal_right;
            p.since=tick;
        }
    }
}

void TrafficStream::update_pass(RoadCar& car,std::uint32_t tick) {
    auto& p=car.pass;
    const auto delta=std::clamp(car.speed/5.,0.,1.)/(seconds*hz);
    switch (p.phase) {
    case PassPhase::signal_left:
        if (tick-p.since>=blink) p.phase=PassPhase::moving_left;
        break;
    case PassPhase::moving_left:
        p.fraction=std::min(1.,p.fraction+delta);
        if (p.fraction>=1.) p.phase=PassPhase::alongside;
        break;
    case PassPhase::signal_right:
        if (tick-p.since>=blink && p.merge_clear) p.phase=PassPhase::moving_right;
        break;
    case PassPhase::moving_right:
        if (p.merge_clear) p.fraction=std::max(0.,p.fraction-delta);
        if (p.fraction<=0.) finish_pass(p,tick,counts_);
        break;
    default: break;
    }
}

void TrafficStream::remove(RoadCar& car) {
    if (car.pass.active()) {
        ++counts_.pass_cancelled;
        car.pass={};
    }
    if (car.recovery.active()) {
        ++incidents_.withdrawn;
        car.recovery={};
    }
    car.station=car.exit;
    if (car.patrol) {
        if (car.priority()) ++patrols_.releases;
        car.patrol->response={};
        ++patrols_.retired;
    } else ++counts_.removed;
}

} // namespace reht2::sim
