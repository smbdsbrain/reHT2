#include "atomic.hpp"
#include "check.hpp"
#include <reht2/session/radio.hpp>
#include <reht2/sim/traffic.hpp>

#include <cmath>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
constexpr double pi=3.141592653589793;

Itinerary straight() {
    Itinerary r;
    r.from="0101";
    r.to="0200";
    r.marks={{{0,0,0},0},{{650,0,0},650000,14},{{1300,0,0},1300000,14},{{2000,0,0},2000000,14}};
    r.legs={{"first",650000,false},{"second",1300000,false},{"third",2000000,false}};
    r.pricing=FreightDistances{2000,2500};
    r.receiver=ReceivingArea{{2000,0,0},1,0,7.5,2,2,200};
    return r;
}

VehicleSpec spec() {
    auto v=session::synthetic_vehicle();
    v.capacity={1000,10};
    v.slot=0;
    v.body=Body::truck;
    return v;
}

Variant lorry() {
    Variant v;
    v.id=72;
    v.kind=VehicleKind::lorry;
    v.trucker=true;
    v.horsepower=240;
    return v;
}

void sight(std::string_view name) {
    TruckPose eye{10,30,1,pi/2}, other{10,70,1,pi/2};
    if (name=="heading") {
        CHECK(traffic_sight(eye,other).lead);
        other.yaw=-pi/2;
        CHECK(traffic_sight(eye,other).facing && !traffic_sight(eye,other).lead);
        other.yaw=0;
        CHECK(!traffic_sight(eye,other).lead);
    } else if (name=="level") {
        other.z=4;
        CHECK(traffic_sight(eye,other).lead);
        other.z=4.001;
        CHECK(!traffic_sight(eye,other).lead);
    } else if (name=="lane") {
        other.x=6;
        CHECK(!traffic_sight(eye,other).lead);
        other.x=7;
        auto v=traffic_sight(eye,other);
        CHECK(v.lead && std::abs(v.lateral-3.)<1e-8 && v.forward==40);
    } else {
        CHECK(name=="range");
        other.y=85;
        CHECK(traffic_sight(eye,other).lead);
        other.y=85.01;
        CHECK(!traffic_sight(eye,other).lead);
        other.y=12;
        CHECK(traffic_sight(eye,other).forward<0 && !traffic_sight(eye,other).lead);
    }
}

struct Scene {
    Itinerary road=straight();
    Fences walls;
    TrafficStream flow;
    std::vector<RoadCar> cars=std::vector<RoadCar>(TrafficStream::capacity);
    RoadUser player{{1000,-3.2,0,0},0};
    TrafficStream::Moves moves{};
    void init(unsigned density=12,VehicleSpec v=spec(),Variant row=lorry()) {
        CHECK(flow.prepare(road,walls,{v},{row},42,density));
    }
    void input(unsigned t,bool spawn=true) {
        flow.update(road,cars,t,spawn ? std::optional<double>{player.cab.x} : std::nullopt,&player,1,moves);
    }
    void step(unsigned t,bool spawn=true) {
        input(t,spawn);
        flow.commit(cars,moves,walls);
    }
};

void setup(std::string_view name) {
    Scene s;
    auto v=lorry();
    if (name=="roles") {
        CHECK(traffic_candidate(v));
        v.police=true;
        CHECK(!traffic_candidate(v));
        v.police=false;
        v.kind=VehicleKind::car;
        CHECK(!traffic_candidate(v));
        v.traffic=true;
        CHECK(traffic_candidate(v));
        v.mafia=true;
        CHECK(!traffic_candidate(v));
        v.mafia=false;
        v.kind=VehicleKind::semitrailer;
        CHECK(!traffic_candidate(v));
        CHECK(!s.flow.prepare(s.road,s.walls,{spec()},{v},42,1));
        return;
    }
    if (name=="invalid") {
        auto wrong=spec();
        wrong.mass_kg=0;
        CHECK(!s.flow.prepare(s.road,s.walls,{wrong},{v},1,3));
        CHECK(!s.flow.prepare(s.road,s.walls,{spec()},{v},1,15));
        v.slot=1;
        CHECK(!s.flow.prepare(s.road,s.walls,{spec()},{v},1,2));
        return;
    }
    if (name=="tractor") {
        auto tractor=spec();
        tractor.body=Body::none;
        v.kind=VehicleKind::tractor;
        s.init(1,tractor,v);
        s.input(1);
        CHECK(s.flow.counts().classes[2]==1 && s.moves[0].mass==tractor.mass_kg &&
              s.moves[0].body==Body::truck && s.cars[0].variant==v.id);
        return;
    }
    if (name=="empty") {
        s.init(0);
        for (unsigned t=1;t<=5*hz;++t) s.step(t);
        CHECK(!s.flow.counts().created && !s.flow.counts().removed);
        return;
    }
    if (name=="blocked" || name=="oneway" || name=="narrow") {
        for (auto& m:s.road.marks) {
            if (name=="narrow") m.width_m=6;
            else m.flags=name=="blocked" ? 64 : 4;
        }
        s.init();
        for (unsigned t=1;t<=20*hz;++t) s.step(t);
        CHECK(!s.flow.counts().oncoming);
        CHECK((s.flow.counts().created>0)==(name=="oneway"));
        return;
    }
    s.init(name=="capacity" ? 2 : 12);
    s.input(1);
    if (name=="capacity") {
        for (unsigned t=2;t<=10*hz;++t) s.step(t);
        CHECK(s.flow.counts().peak==2);
        return;
    }
    CHECK(s.flow.counts().created==3);
    if (name=="spacing") {
        for (unsigned i=0;i<3;++i) {
            const auto& c=s.cars[i];
            CHECK(c.live() && std::abs(c.station-1000.)>=160. && std::abs(c.station-1000.)<=320.);
            CHECK(c.slot==0 && c.variant==72 && c.mass==spec().mass_kg && c.revision==i+1);
            for (unsigned j=0;j<i;++j)
                CHECK(std::hypot(c.cab.x-s.cars[j].cab.x,c.cab.y-s.cars[j].cab.y)>=28.);
        }
    } else if (name=="reuse") {
        s.player.cab.x=0;
        s.step(2);
        CHECK(s.flow.counts().removed==3 && !s.cars.front().live());
        s.step(3*hz);
        CHECK(s.cars[0].revision==4 && s.flow.counts().created==4);
        Signal first{129,Channel::driver,1,30},second{129,Channel::driver,s.cars[0].revision,30};
        CHECK(!first.same(second));
    } else if (name=="age") {
        s.player.cab.x=s.cars[0].station+350.;
        s.step(72*hz);
        CHECK(s.cars[0].revision==1 && s.cars[0].live());
        s.step(72*hz+1);
        CHECK(!s.cars[0].live());
    } else {
        CHECK(name=="repeat");
        Scene other;
        other.init();
        other.input(1);
        for (unsigned t=2;t<=50*hz;++t) {
            s.step(t);
            other.step(t);
            for (unsigned i=0;i<s.cars.size();++i) {
                const auto& a=s.cars[i];
                const auto& b=other.cars[i];
                CHECK(a.station==b.station && a.speed==b.speed && a.reverse==b.reverse && a.revision==b.revision);
            }
        }
        CHECK(s.flow.counts().oncoming>0 && s.flow.counts().oncoming<s.flow.counts().created);
    }
}

void path(std::string_view name) {
    Scene s;
    if (name=="curve")
        s.road.marks={{{0,0,0},0},{{1000,0,0},1000000,14},{{1000,1000,0},2000000,14}};
    if (name=="wall") CHECK(s.walls.build({{{960,-10,0},{960,10,0}}}));
    s.init();
    auto& a=s.cars[0];
    a={955,18,22,1955,{955,-3.2,0,0}};
    if (name=="wall") {
        s.player.cab.x=1500;
        for (unsigned t=1;t<=3*hz;++t) {
            s.step(t,false);
            CHECK(a.cab.x<960 && a.station<960);
        }
        CHECK(s.flow.counts().contacts && a.station>955 && a.speed<.1);
        return;
    }
    if (name=="constraint") {
        s.input(2,false);
        auto& m=s.moves[0];
        m.to.x=m.from.x+.02;
        s.flow.commit(s.cars,s.moves,s.walls);
        CHECK(std::abs(a.station-955.02)<.00001);
        return;
    }
    if (name=="curve") {
        s.input(2,false);
        CHECK(s.moves[0].speed<a.speed && s.flow.counts().braking==1);
        return;
    }
    if (name=="reverse") {
        a.reverse=true;
        a.exit=25;
        a.cab={955,3.2,0,pi};
        for (unsigned t=1;t<=40*hz;++t) s.step(t,false);
        CHECK(a.live() && a.station<650 && a.cab.y>3 && std::cos(a.cab.yaw)<-.99);
        for (unsigned t=40*hz+1;t<=50*hz;++t) s.step(t,false);
        CHECK(!a.live() && a.station==25 && s.flow.counts().removed==1);
        return;
    }
    if (name=="rooms") {
        a={500,22,22,1955,{500,-3.2,0,0}};
        s.player.cab.y=4;
        for (unsigned t=1;t<=45*hz;++t) s.step(t,false);
        CHECK(a.live() && a.station>1300 && a.cab.y<0 && !s.flow.counts().following);
        return;
    }
    if (name=="touch") {
        for (unsigned tick=1;tick<=4;++tick) {
            a={955,20,20,1955,{955,-3.2,0,0}};
            s.cars[1]={959.5,0,0,1955,{959.5,-3.2,0,0}};
            if (tick==3) s.cars[1].exit=0;
            s.step(tick,false);
        }
        CHECK(s.flow.counts().contacts==2 && s.flow.counts().contact_ticks==3);
        CHECK(s.flow.incidents().pairs==2 && s.flow.incidents().episodes==1 && !s.flow.incidents().barriers);
        s.cars[1]={959.5,0,0,1955,{959.5,-3.2,0,0}};
        s.cars[1].revision=4;
        a={955,20,20,1955,{955,-3.2,0,0}};
        s.step(5,false);
        CHECK(s.flow.counts().contacts==3 && s.flow.counts().contact_ticks==4);
        CHECK(s.flow.incidents().pairs==3 && s.flow.incidents().last.second==4 && s.flow.incidents().last.tick==5);
        CHECK(s.flow.incidents().episodes==2);
        for (unsigned tick:{65u,126u}) {
            s.cars[1]={959.5,0,0,1955,{959.5,-3.2,0,0}};
            s.cars[1].revision=4;
            a={955,20,20,1955,{955,-3.2,0,0}};
            s.step(tick,false);
            CHECK(s.flow.incidents().episodes==(tick==65 ? 2u : 3u));
        }
        return;
    }
    if (name=="collision") {
        a={955,20,20,1955,{955,-3.2,0,0}};
        s.cars[1]={959.5,0,0,1955,{959.5,-3.2,0,0}};
        s.step(1,false);
        CHECK(s.flow.counts().contacts && a.speed<15 && s.cars[1].speed>5);
        return;
    }
    if (name=="clear") {
        s.player.cab.y=3;
        for (unsigned t=1;t<=3*hz;++t) s.step(t,false);
        CHECK(a.station>1000 && a.speed>20 && !s.flow.counts().following);
        return;
    }
    CHECK(name=="brake" || name=="restart");
    for (unsigned t=1;t<=10*hz;++t) s.step(t,false);
    CHECK(s.flow.counts().braking>0 && s.flow.counts().following>0 && s.flow.counts().stopped);
    CHECK(a.speed<.1 && a.station<991 && a.station>978);
    if (name=="brake") return;
    const auto at=a.station;
    s.player.cab.x=1200;
    for (unsigned t=10*hz+1;t<=15*hz;++t) s.step(t,false);
    CHECK(a.station>at+10. && a.speed>5.);
}

void trip(std::string_view name) {
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,40000000000ull,0,0,Product{"ITEM",0,Body::truck,5,.25,100,.8,.75}};
    auto run=std::get<session::Delivery>(session::Delivery::create(o,straight(),spec()));
    const auto initial=run.cars();
    if (name=="control") {
        CHECK(!run.set_lead_speed(999) && !run.set_lead_speed(40001) && run.set_lead_speed(10200));
        CHECK(run.cars()[0].mm_s==10200 && run.cars()[1].mm_s==initial[1].mm_s && run.cars()[2].mm_s==initial[2].mm_s);
        CHECK(run.enable_race({},{}));
        CHECK(!run.set_lead_speed(11000) && std::abs(run.race()->flow()[0].speed-10.2)<1e-8);
        return;
    }
    CHECK(!run.enable_traffic({spec()},{lorry()}));
    CHECK(run.enable_race({},{}));
    CHECK(run.enable_traffic({spec()},{lorry()}));
    CHECK(!run.enable_traffic({spec()},{lorry()}));
    run.step(DepotAction::load);
    run.step();
    CHECK(run.race()->stream()->counts().created>=1);
    if (name=="peers") {
        Radio::Peers peers;
        session::radio_peers(peers,&run,nullptr,0);
        CHECK(peers.size()==run.race()->stream()->counts().created);
        for (const auto& peer:peers) {
            const auto& c=run.race()->flow().at(peer.id-129);
            CHECK(peer.revision==c.revision && peer.revision && peer.position[0]==c.cab.x);
        }
        return;
    }
    CHECK(name=="paid");
    while (!run.finished()) run.step();
    CHECK(run.success() && run.race()->field()==1 && run.place()==1);
    CHECK(run.race()->stream()->counts().oncoming && run.race()->stream()->counts().peak<=12);
}
} // namespace

static bool run_case(std::string_view key) {
    if (key.substr(0,6)=="sight.") sight(key.substr(6));
    else if (key.substr(0,5)=="path.") path(key.substr(5));
    else if (key.substr(0,5)=="trip.") trip(key.substr(5));
    else setup(key);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
