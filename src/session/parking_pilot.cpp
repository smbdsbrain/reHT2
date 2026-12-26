#include <reht2/session/freight_world.hpp>
#include <reht2/sim/roam.hpp>
#include <algorithm>
#include <cmath>
#include <map>
#include <queue>

namespace reht2::session {
using namespace model;
namespace {
constexpr double interval=3.,pi=3.141592653589793;
struct Node {
    double x,y,yaw,travel;
    std::size_t parent;
    bool reverse;
};
struct Option {
    double score;
    std::size_t index;
    bool operator<(Option b) const noexcept {
        return score!=b.score ? score>b.score : index>b.index;
    }
};
using Key=std::array<int,4>;
Key key(const Node& n) {
    return {int(std::lround(n.x)),int(std::lround(n.y)),
            int(std::lround(n.yaw*12./pi))%24,n.reverse ? 1 : 0};
}
bool clear(const RoadWindow& road,const Node& a,const Node& b,double height) {
    TripState old{},step{};
    step.z=old.z=height;
    old.x=a.x; old.y=a.y; old.yaw=a.yaw;
    step.x=b.x; step.y=b.y; step.yaw=b.yaw;
    // Leave room for steering latency at a corner. The collision solver
    // uses the exact body, these extra sweeps only affect the planned path.
    for (double offset:{0.,-1.,1.}) {
        old.x=a.x-offset*std::sin(a.yaw); old.y=a.y+offset*std::cos(a.yaw);
        step.x=b.x-offset*std::sin(b.yaw); step.y=b.y+offset*std::cos(b.yaw);
        if (sim::contact(road,old,step,false)) return false;
    }
    return true;
}
}

bool ParkingPilot::choose(const RoadWindow& world,const TripState& s,Location target) {
    *this={};
    const auto distance=[&](auto x,auto y){return std::hypot(x-target[0],y-target[1]);};
    const auto gap=distance(s.x,s.y);
    if (!(gap<=200. && std::abs(s.z-target[2])<6. && std::abs(s.x)<=1.e6 &&
          std::abs(s.y)<=1.e6 && std::abs(s.yaw)<1.e5)) return false;
    target_=target;
    // Keep only nearby static barriers. The real truck still samples the
    // complete world, suspension and moving traffic at every physical step.
    RoadWindow walls;
    auto& local=walls.cells.emplace_back();
    constexpr double margin=65;
    for (const auto& cell:world.cells) for (const auto& wall:cell.walls) {
        const auto& a=wall[0]; const auto& b=wall[1];
        if (std::min(a.x,b.x)>std::max(s.x,target[0])+margin ||
            std::max(a.x,b.x)<std::min(s.x,target[0])-margin ||
            std::min(a.y,b.y)>std::max(s.y,target[1])+margin ||
            std::max(a.y,b.y)<std::min(s.y,target[1])-margin ||
            std::min(a.z,b.z)>s.z+3. || std::max(a.z,b.z)<s.z-3.) continue;
        local.walls.push_back(wall);
    }
    const auto start=Node{s.x,s.y,s.yaw,0,0,false};
    // Predict the simple approach first. Trying a straight line would miss
    // the initial swing of the nose when leaving a loading bay.
    auto pose=s;
    pose.drive.speed_m_s=0.;
    bool direct=gap<=9.5;
    for (unsigned i=0;i<500 && !direct;++i) {
        const auto in=parking_command(pose,target);
        auto next=pose;
        const double ds=in.pedals.selector==Selector::reverse ? -.5 : .5;
        const auto turn=ds*std::tan(in.steer*.00048)/(2*half_base);
        next.x+=ds*std::cos(pose.yaw+turn*.5);
        next.y+=ds*std::sin(pose.yaw+turn*.5);
        next.yaw+=turn;
        if (sim::contact(walls,pose,next,false)) break;
        pose=next;
        direct=distance(pose.x,pose.y)<=9.5;
    }
    if (direct) { valid_=true; return true; }

    // Search in position and heading, with a choice of forward or reverse
    // at departure. Each edge is a three metre arc with a swept body.
    std::vector<Node> nodes{start};
    std::priority_queue<Option> queue;
    std::map<Key,double> best;
    queue.push({gap,0});
    best[key(start)]=0;
    while (!queue.empty() && nodes.size()<12000) {
        const auto i=queue.top().index;
        const auto a=nodes[i];
        queue.pop();
        if (a.travel>best[key(a)]) continue;
        if (distance(a.x,a.y)<=9.) {
            for (auto k=i;k;k=nodes[k].parent) path_.push_back({nodes[k].x,nodes[k].y,s.z});
            std::reverse(path_.begin(),path_.end());
            reverse_=a.reverse;
            valid_=true;
            return true;
        }
        for (bool rev:{false,true}) {
            if (i && rev!=a.reverse) continue;
            const double ds=rev ? -interval : interval;
            for (int steering:{0,-1,1}) {
                const double turn=ds*std::tan(steering*.37)/(2*half_base);
                const auto angle=a.yaw+turn*.5;
                const auto cost=a.travel+interval+(steering ? .08 : 0.)+(rev ? .1 : 0.);
                Node b{a.x+ds*std::cos(angle),a.y+ds*std::sin(angle),a.yaw+turn,cost,i,rev};
                const auto left=distance(b.x,b.y);
                if (left+cost>gap+116) continue;
                auto id=key(b);
                auto prior=best.find(id);
                if (prior!=best.end() && prior->second<=cost) continue;
                if (!clear(walls,a,b,s.z)) continue;
                best[id]=cost;
                queue.push({cost+left*1.25,nodes.size()});
                nodes.push_back(b);
            }
        }
    }
    return false;
}

TripInput ParkingPilot::command(const TripState& s) noexcept {
    TripInput keys{};
    keys.pedals.brake=1000;
    if (!valid_) return keys;
    if (path_.empty()) return parking_command(s,target_);
    const auto gap=[&](const auto& p){return std::hypot(p.x-s.x,p.y-s.y);};
    const auto range=std::hypot(target_[0]-s.x,target_[1]-s.y);
    if (!(range>9.) || !std::isfinite(s.yaw) || !std::isfinite(s.drive.speed_m_s)) return keys;
    while (next_+1<path_.size() && gap(path_[next_])<2.8) ++next_;
    const auto& p=path_[next_];
    const auto x=p.x-s.x,y=p.y-s.y;
    const auto side=y*std::cos(s.yaw)-x*std::sin(s.yaw);
    const auto steer=std::atan2(4*half_base*side,x*x+y*y);
    keys.steer=int(std::clamp(std::round(steer*1000/.48),-1000.,1000.));
    const auto speed=reverse_ ? -s.drive.speed_m_s : s.drive.speed_m_s;
    if (speed<-.01) return keys;
    keys.pedals.selector=reverse_ ? Selector::reverse : Selector::drive;
    const auto desired=std::min(reverse_ ? 2.8 : 3.8,std::sqrt((range-9.)*2.4));
    keys.pedals.brake=speed>desired ? unsigned(std::min(1000.,(speed-desired)*450)) : 0;
    if (speed<desired) keys.pedals.throttle=unsigned(std::clamp(180.+(desired-speed)*320.,0.,1000.));
    return keys;
}
} // namespace reht2::session
