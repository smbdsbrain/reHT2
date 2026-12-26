#include "atomic.hpp"
#include "check.hpp"
#include <reht2/sim/traffic.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;

void detector(std::string_view key) {
    std::vector<RoadUser> users={{{0.,0.,0.}},{{19.999,0.,0.}},{{39.998,0.,0.}}};
    std::vector<RoadCar> cars;
    unsigned expected=3;
    if (key=="pair") { users.pop_back(); expected=2; }
    else if (key=="no_self") { users.resize(1); expected=0; }
    else if (key=="speed") { users.front().speed=5.; expected=2; }
    else if (key=="slow") users.front().speed=4.999;
    else if (key=="radius") { users.back().cab.x=39.999; expected=2; }
    else if (key=="height") { users[1].cab.z=2.; expected=0; }
    else if (key=="disjoint") {
        users.back().cab.x=100.;
        users.push_back({{103.,0.,0.}});
        expected=4;
    } else if (key=="dense") {
        for (auto& r:users) r.cab.x=0.;
    } else if (key=="virtual") { users[1].local=false; expected=0; }
    else if (key=="clear") {
        Congestion jam;
        jam.sample(users.data(),users.size(),cars);
        jam.sample(users.data(),users.size(),cars);
        CHECK(jam.active() && jam.episodes==1);
        jam.sample(nullptr,0,cars);
        CHECK(!jam.active() && jam.neighbours==0);
        jam.sample(users.data(),users.size(),cars);
        CHECK(jam.active() && jam.episodes==2 && jam.samples==4);
        return;
    } else {
        RoadCar car;
        car.local=true;
        car.exit=10.;
        car.cab=users.back().cab;
        users.pop_back();
        if (key=="stand") { car.departure=Departure{}; expected=2; }
        else if (key=="released") { car.departure=Departure{}; car.departure->released=1; }
        else if (key=="expired") { car.station=10.; expected=2; }
        else CHECK(key=="traffic");
        cars.push_back(car);
    }
    Congestion jam;
    jam.sample(users.data(),users.size(),cars);
    CHECK(jam.neighbours==expected && jam.active()==(expected>=3));
}

TrafficLink link(unsigned from,unsigned to,const Location& a,const Location& b) {
    TrafficLink arc;
    arc.a=from; arc.b=to;
    arc.width=12.;
    arc.flags=4;
    arc.room="track";
    arc.marks={{a,0.},{b,std::hypot(b[0]-a[0],b[1]-a[1])}};
    return arc;
}

TrafficNetwork map() {
    TrafficNetwork m;
    const Location end{1500.,0.,0.};
    m.links={link(0,1,{0.,0.,0.},end)};
    TrafficGoal goal;
    goal.node=7;
    goal.vertex=1;
    goal.point=end;
    goal.next={{1500.,0,true},{0.}};
    m.goals={goal};
    return m;
}

void lanes(std::string_view key) {
    auto m=map();
    TrafficPath p,q;
    if (key=="brake") {
        // Both approaches are committed. The first is slightly closer
        // but the second driver would overrun the crossing under braking.
        m.links.push_back(link(2,3,{495.5,-500.,0.},{495.5,500.,0.}));
        TrafficGoal goal;
        goal.node=10;
        goal.point={495.5,500.,0.};
        goal.next={{},{},{1000.,1,true},{0.}};
        m.goals.push_back(goal);
        CHECK(p.start(m,0,100.,0) && q.start(m,1,100.,1));
        p.prepare_lane(m,390.);
        q.prepare_lane(m,378.);
        const auto c=p.overlap(391.,5.,q,378.,13.,true);
        CHECK(c && !c->first_goes);
        const auto r=q.overlap(378.,13.,p,391.,5.,false);
        CHECK(r && r->first_goes);
        return;
    }
    if (key=="return") {
        m.links.push_back(link(1,2,m.goals[0].point,{0.,0.,0.}));
        m.goals[0].vertex=2;
        m.goals[0].point={0.,0.,0.};
        m.goals[0].next={{3000.,0,true},{1500.,1,true},{0.}};
        CHECK(p.start(m,0,1450.,0));
        p.prepare_lane(m,0.);
        CHECK(p.cab(40.).y< -3. && p.cab(60.).y>3.);
        CHECK(std::sin(p.cab(50.).yaw)>.95);
        for (unsigned j=0;j<800;++j) {
            const auto s=30.+.05*j;
            const auto a=p.cab(s),b=p.cab(s+.05);
            const auto advance=(b.x-a.x)*std::cos(a.yaw)+(b.y-a.y)*std::sin(a.yaw);
            CHECK(advance>.008 && advance<.15);
        }
        CHECK(p.position(49.).link==0 && p.position(51.).link==1);
        return;
    }
    const double level=key=="bridge" ? 6. : 0.;
    const double side=key=="wide" ? 5. : 2.;
    const Location end{1500.,side,level};
    auto arc=link(2,3,{0.,10.,level},end);
    arc.marks={{{0.,10.,level},0.},{{80.,side,level},80.},{end,1500.}};
    m.links.push_back(arc);
    TrafficGoal goal;
    goal.node=10;
    goal.point=end;
    goal.next={{},{},{1500.,1,true},{0.}};
    m.goals.push_back(goal);
    CHECK(p.start(m,0,10.,0) && q.start(m,1,10.,1));
    p.prepare_lane(m,0.);
    q.prepare_lane(m,0.);
    const auto c=p.overlap(20.,12.,q,20.,12.,false,true);
    if (key=="bridge" || key=="wide") CHECK(!c);
    else if (key=="parallel") {
        CHECK(!p.crossing(20.,12.,q,20.,12.,false) && !p.merge(20.,12.,q,20.,12.,false));
        CHECK(c && c->first_goes && c->second>15.);
        const auto inverse=q.overlap(20.,12.,p,20.,12.,true,false);
        CHECK(inverse && !inverse->first_goes && inverse->first==c->second);
    } else if (key=="committed") {
        const auto late=p.overlap(20.,12.,q,58.,12.,true,true);
        CHECK(late && !late->first_goes);
    } else {
        CHECK(key=="same");
        CHECK(!p.overlap(20.,12.,p,30.,4.,true));
    }
}

struct Scene {
    TrafficStream flow;
    Itinerary road;
    Fences walls;
    std::vector<RoadCar> cars{3};
    TrafficStream::Moves moves{};
    RoadUser users[3]={{{125.,-4.5,0.},0.,125.},{{125.,-.5,0.}},{{220.,-.5,0.,3.14159265},15.}};
    unsigned tick=0;

    explicit Scene(std::string_view key) {
        auto net=map();
        if (key=="solid") net.links[0].no_passing=true;
        if (key=="wall") CHECK(walls.build({{{110.,-.5,0.},{150.,-.5,0.}}}));
        road.marks={{{0.,0.,0.},0},{net.goals[0].point,1500000,12.}};
        road.receiver=ReceivingArea{net.goals[0].point};
        road.legs={{"track",1500000,false,0,true}};
        VehicleSpec tech{};
        tech.body=Body::truck;
        tech.mass_kg=6500.;
        Variant truck{};
        truck.kind=VehicleKind::lorry;
        truck.trucker=true;
        truck.id=10;
        truck.horsepower=160;
        CHECK(flow.prepare(road,walls,{tech},{truck},4,3) && flow.connect(road,std::move(net)));
    }
    bool place(double at=60.) { return flow.place(cars,10,0,at,0,10.,walls); }
    void run(unsigned until,unsigned n) {
        while (tick<until) {
            flow.update(road,cars,++tick,125.,users,n,moves,&walls);
            for (auto& move:moves) if (move.mass) {
                for (unsigned i=0;i<n;++i) {
                    const auto& p=users[i].cab;
                    Motion stop{p,p,10000.,0.,Body::truck};
                    CHECK(!collide(stop,move));
                }
            }
            flow.commit(cars,moves,walls);
            CHECK(!flow.counts().contacts);
        }
    }
};

void committed(std::string_view key) {
    Scene s(key);
    CHECK(s.place());
    auto& car=s.cars[0];
    const auto p=car.cab;
    car.speed=0.;
    RoadUser eye{{p.x,p.y-15.,p.z,1.57079632679},7.,0.};
    if (key=="rear") eye.cab.x-=6.;
    if (key=="short") {
        eye.cab.x-=6.;
        car.body=Body::car;
    }
    if (key=="bridge") eye.cab.z+=5.;
    if (key=="behind") eye.cab.y+=30.;
    if (key=="resume") {
        // The turning truck is already across the other lane. Its rear
        // must clear while the driver on the approach holds the brakes.
        s.users[0]=eye;
        s.run(6*hz,1);
        CHECK(car.station>10. && car.speed>1.);
        CHECK(!s.flow.crossing(s.road,eye,car,0));
        return;
    }
    const auto gap=s.flow.crossing(s.road,eye,car,0);
    if (key=="cab" || key=="rear") CHECK(gap && std::abs(*gap-15.)<.01);
    else CHECK(!gap);
}

void queue(std::string_view key) {
    Scene s(key);
    auto& jam=s.flow.congestion();
    CHECK(s.place());
    if (key=="overlap") {
        CHECK(!s.place(65.) && !s.place(50.) && s.place(30.));
        CHECK(s.flow.counts().created==2 && s.cars[1].revision==2);
        return;
    }
    if (key=="invalid") {
        CHECK(!s.flow.place(s.cars,11,0,20.,0,10.,s.walls));
        CHECK(!s.flow.place(s.cars,10,1,20.,0,10.,s.walls));
        CHECK(!s.flow.place(s.cars,10,0,20.,0,std::numeric_limits<double>::quiet_NaN(),s.walls));
        CHECK(!s.place(-1.) && !s.place(1600.) && s.flow.counts().created==1);
        return;
    }
    CHECK(s.place(38.) && s.place(16.));
    if (key=="short") {
        s.run(6*hz,2);
        s.run(25*hz,0);
        CHECK(!jam.horns && !jam.detours && !jam.active() && s.cars.back().station>140.);
        return;
    }
    s.run(1103,2);
    CHECK(!jam.active() && !jam.samples);
    s.run(1104,2);
    CHECK(jam.active() && jam.samples==1 && jam.neighbours==5);
    if (key=="cadence") {
        s.run(2207,0);
        CHECK(jam.active() && jam.samples==1);
        s.run(2208,0);
        CHECK(!jam.active() && jam.samples==2);
        return;
    }
    s.run(30*hz,2);
    CHECK(jam.horns==3 && !jam.detours && jam.episodes==1);
    const auto held=s.cars[0].station;
    CHECK(held>35. && held<46.);
    if (key=="suppress") {
        // The normal distance rule will free the last driver.
        s.cars.back().cab.y=900.;
        s.run(35*hz,2);
        CHECK(jam.suppressed && s.flow.counts().removed==1 && !s.cars.back().live());
        s.run(60*hz,1);
        CHECK(s.flow.counts().created>3);
        return;
    }
    if (key=="hold") {
        s.run(100*hz,2);
        CHECK(s.cars[0].station==held && jam.horns==3 && !jam.detours && jam.active());
    } else if (key=="both") {
        const auto before=s.cars;
        s.run(40*hz,0);
        CHECK(!jam.active() && !jam.detours);
        for (unsigned i=0;i<3;++i)
            CHECK(s.cars[i].station>=before[i].station+12. && s.cars[i].speed>1.);
        s.run(50*hz,0);
        for (const auto& car:s.cars) CHECK(car.cab.x>140.);
    } else if (key=="solid" || key=="wall" || key=="opposing") {
        if (key=="opposing") s.users[1]=s.users[2];
        s.run(45*hz,key=="opposing" ? 2 : 1);
        CHECK(!jam.detours && s.cars[0].station==held);
    } else if (key=="reclose" || key=="withdraw") {
        s.run(30*hz+24,1);
        CHECK(s.cars[0].queue.active());
        s.run(31*hz,key=="withdraw" ? 0 : 2);
        CHECK(!s.cars[0].queue.active() && jam.detours==1 && jam.cancelled==1);
        if (key=="reclose") {
            s.run(35*hz,2);
            CHECK(s.cars[0].station==held && jam.horns==3);
        } else CHECK(s.cars[0].station>held);
    } else if (key=="signal") {
        s.run(30*hz+12,1);
        const auto& q=s.cars.front().queue;
        CHECK(q.active() && q.signal(held)==1);
        s.run(q.starts-1,1);
        CHECK(s.cars[0].station==held && q.offset(held)==0.);
        s.run(36*hz,1);
        CHECK(s.cars[0].offset()>3.9);
    } else {
        CHECK(key=="bypass");
        s.run(90*hz,1);
        CHECK(jam.detours==3 && jam.returns==3 && !jam.active());
        for (const auto& car:s.cars)
            CHECK(car.live() && !car.queue.active() && car.station>150. && car.offset()==0.);
    }
    for (unsigned i=0;i<3;++i) CHECK(s.cars[i].revision==i+1);
}
} // namespace

static bool run_case(std::string_view key) {
    if (key.substr(0,5)=="lane.") lanes(key.substr(5));
    else if (key.substr(0,6)=="block.") committed(key.substr(6));
    else if (key.substr(0,6)=="queue.") queue(key.substr(6));
    else detector(key);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
