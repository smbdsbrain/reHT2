#include "atomic.hpp"
#include "patrol_world.hpp"

namespace {
using namespace patrol_world;
using namespace reht2;
using namespace sim;
using namespace model;

void decision(std::string_view key) {
    const auto test=[](unsigned w,double d,double ahead=0.,double v=10.,double target=10.,double health=1.) {
        return PatrolResponse::decide(w,health,d,ahead,v,target);
    };
    if (key=="idle") CHECK(!test(0,20.).priority && !test(0,20.,0.,1.,0.).brake);
    else if (key=="warning") CHECK(test(1,90.).priority && test(19,80.).priority);
    else if (key=="other") CHECK(!test(20,1.).priority && !test(30,1.).priority);
    else if (key=="range") CHECK(test(1,99.999).priority && !test(1,100.).priority);
    else if (key=="broken") {
        auto r=test(1,20.,0.,10.,0.,.3);
        CHECK(r.disabled && r.brake && !r.priority && !r.stopped);
        CHECK(test(1,20.,0.,10.,0.,.301).priority);
    } else if (key=="ahead") CHECK(test(2,20.001,1.).brake && !test(2,20.,1.).brake);
    else if (key=="behind") CHECK(!test(2,30.,0.).brake && !test(2,30.,-1.).brake);
    else if (key=="far") CHECK(!test(2,40.,1.,0.,0.).brake && test(2,39.999,1.).brake);
    else if (key=="target") CHECK(test(2,5.,-1.,10.,.999).brake && !test(2,5.,-1.,10.,1.).brake);
    else if (key=="stationary") CHECK(test(2,35.,0.,.999,.999).stopped && !test(2,35.,0.,1.,.999).stopped);
    else if (key=="base") CHECK(std::abs(Patrol::pace(0.)*3.6-65.)<1e-8 && Patrol::pace(12.)==Patrol::pace(0.));
    else if (key=="pace") CHECK(Patrol::pace(20.)==26. && Patrol::pace(30.)==39.);
    else if (key=="post") {
        Patrol p{72};
        CHECK(p.detects(49.999,20.001) && !p.detects(50.,21.) && !p.detects(1.,20.));
        p.condition=.3;
        CHECK(!p.detects(5.,40.) && !Patrol{}.detects(5.,40.));
    } else CHECK(false);
}

void warning(std::string_view key) {
    PatrolLog log;
    log.report();
    log.update(40,false,false,13.);
    CHECK(log.warning==1 && !log.calls);
    log.update(120,true,false,13.);
    log.report();
    CHECK(log.alerts==1 && log.calls==1 && log.warning==2);
    log.update(120+30*hz,true,false,13.);
    CHECK(!log.repeats);
    if (key=="paused") {
        log.update(5000,false,false,13.);
        log.update(5001,true,false,1.);
        CHECK(log.warning==2 && !log.repeats);
        return;
    }
    log.update(121+30*hz,true,false,13.);
    CHECK(log.warning==3 && log.repeats==1);
    if (key=="comply") {
        log.update(4000,true,true,.2);
        CHECK(log.complied==1 && !log.warning);
        log.report();
        log.update(4001,true,false,13.);
        CHECK(log.alerts==2 && log.calls==2 && log.warning==2 && log.since==4001);
    } else {
        CHECK(key=="repeat");
        log.update(121+50*hz,true,false,13.);
        CHECK(log.warning==3);
        log.update(122+50*hz,true,false,13.);
        log.update(123+50*hz,true,false,13.);
        CHECK(log.warning==4 && log.ignored==1 && log.calls==1);
    }
}

void placement(std::string_view key) {
    World w;
    const PatrolStart start{0,0,50.,10.};
    if (key=="roles") {
        auto v=variant();
        CHECK(!traffic_candidate(v));
        v.mafia=true;
        CHECK(!w.flow.deploy(w.cars,w.walls,{car()},{v},{start}));
        CHECK(!w.flow.deploy(w.cars,w.walls,{car()},{variant(false)},{start}));
        CHECK(!w.flow.deploy(w.cars,w.walls,{}, {variant()},{start}));
    } else if (key=="overlap") {
        CHECK(!w.add({start,start}) && !w.flow.patrols().deployed && w.cars.empty());
        CHECK(w.add({start}) && !w.add({start}));
    } else if (key=="invalid") {
        CHECK(!w.add({start,{7,0,110.,0.}}) && !w.add({{0,3,150.,0.}}));
        CHECK(!w.add({{0,0,120.,1.,60}}) && !w.add({{0,0,120.,0.,5}}));
        CHECK(!w.add({{0,0,120.,0.,0,std::numeric_limits<double>::quiet_NaN()}}));
        CHECK(!w.add({{0,0,120.,-1.}}) && w.cars.empty());
    } else if (key=="large") {
        CHECK(!w.add(std::vector<PatrolStart>(16,start)));
        w.cars.resize(TrafficStream::capacity+TrafficStream::stand_limit);
        CHECK(w.add({}) && w.cars.size()==TrafficStream::slots);
        w.run(10);
        CHECK(!w.flow.counts().created && w.flow.patrols().deployed==15);
    } else if (key=="late") {
        w.run(1);
        CHECK(!w.add() && !w.flow.patrols().deployed);
    } else if (key=="return") {
        const auto m=network();
        TrafficPath lane;
        CHECK(lane.start(m,0,600.,0));
        CHECK(!lane.extend(m,1));
        CHECK(lane.extend(m,1,true));
        CHECK(lane.length()==3400. && lane.position(1410.).along==1990.);
        CHECK(!lane.position(1410.).forward);
    } else if (key=="long") {
        const auto m=network();
        TrafficPath lane;
        CHECK(lane.start(m,0,600.,0));
        for (unsigned i=1;i<=80;++i) {
            CHECK(lane.extend(m,i%2,true));
            CHECK(lane.length()==1400.+i*2000.);
            const auto next=lane.position(lane.length()-10.);
            CHECK(next.forward==(i%2==0) && next.along==(i%2==0 ? 1990. : 10.));
        }
    } else if (key=="high") {
        w.cars.resize(TrafficStream::capacity+TrafficStream::stand_limit);
        std::vector<PatrolStart> grid;
        for (unsigned i=0;i<6;++i) grid.push_back({0,0,600.+100.*i,0.,72});
        grid.push_back({0,0,65.,0.,72});
        grid.push_back({0,0,50.,26.});
        CHECK(w.add(grid));
        w.run(hz);
        const auto first=TrafficStream::capacity+TrafficStream::stand_limit+grid.size()-2;
        CHECK(first>=32 && w.cars.size()==first+2);
        CHECK(w.cars[first].local && w.cars[first+1].local);
        CHECK(w.flow.counts().contacts && w.flow.counts().contacts==w.flow.incidents().pairs);
    } else if (key=="seed") {
        World b;
        CHECK(w.add({}) && b.add({}));
        w.run(240); b.run(240);
        CHECK(w.cars.size()==15 && b.cars.size()==15);
        for (unsigned i=0;i<15;++i) {
            const auto& c=w.cars[i];
            CHECK(c.station==b.cars[i].station && c.cab.x==b.cars[i].cab.x && c.cab.y==b.cars[i].cab.y);
            CHECK(c.variant==9 && c.patrol && !c.departure && !c.parked());
            if (i) CHECK(c.revision!=w.cars[i-1].revision);
        }
    } else CHECK(false);
}

void route(std::string_view key) {
    World w;
    if (key=="join") {
        World lane(1);
        CHECK(lane.flow.place(lane.cars,8,0,90.,0,0.,lane.walls));
        CHECK(lane.add({{0,0,45.,20.}}));
        auto& patrol=lane.cars[1];
        lane.player.cab={210.,50.,0.,0.};
        lane.run(2*hz);
        CHECK(!patrol.local && !lane.moves[1].mass && patrol.speed<18.);
        CHECK(lane.cars[0].cab.x-patrol.cab.x>10.);
        lane.player.cab={110.,40.,0.,0.};
        lane.run(5*hz);
        CHECK(patrol.local && patrol.speed>10. && !lane.flow.counts().contacts);
        return;
    }
    if (key=="arrival") {
        CHECK(w.add({{0,0,1950.,10.}}));
        w.run(600);
        CHECK(w.flow.patrols().renewed==1 && w.cars[0].route->goal==8 && w.cars[0].live());
        CHECK(!w.flow.counts().renewed && !w.flow.counts().removed);
        return;
    }
    if (key=="multiple") {
        CHECK(w.add({{0,0,45.,10.},{0,0,81.,10.}}));
        w.flow.report_violation();
        w.run(10);
        const auto& c=w.flow.patrols();
        CHECK(c.activations==2 && c.calls==1 && c.warning==2 && c.active_ticks==20);
        return;
    }
    if (key=="watch" || key=="silent") {
        CHECK(w.add({{0,0,55.,0.,72}}));
        w.player.cab={97.,5.,0.,0.};
        w.player.speed=key=="watch" ? 20.001 : 20.;
        w.run(10);
        if (key=="watch") {
            CHECK(w.cars[0].priority() && w.cars[0].speed>0. && w.flow.patrols().detected==1);
            CHECK(!w.cars[0].patrol->post_kmh);
        } else CHECK(!w.cars[0].priority() && !w.cars[0].speed && !w.flow.patrols().alerts);
        return;
    }
    CHECK(w.add());
    const auto& car=w.cars.front();
    const auto& log=w.flow.patrols();
    if (key=="far") {
        w.player.cab.y=1000.;
        w.run(90*hz);
        CHECK(car.live() && !car.local && !w.moves[0].mass && !w.flow.counts().removed);
        CHECK(std::abs(car.station-1625.)<1e-6);
    } else if (key=="speed") {
        w.run(6*hz);
        CHECK(car.speed==20. && !car.priority());
        w.player.cab={car.cab.x,55.,0.,0.};
        w.flow.report_violation();
        w.run(hz);
        CHECK(car.priority() && car.speed>22.);
        w.flow.clear_violation();
        w.run(hz);
        CHECK(!car.priority() && car.speed==20. && log.releases==1);
    } else if (key=="leave" || key=="withdraw") {
        w.flow.report_violation();
        w.run(1);
        CHECK(car.priority());
        w.player.cab={car.cab.x,130.,0.,0.};
        w.run(1,key=="leave");
        CHECK(!car.priority() && log.releases==1 && car.local==(key=="leave"));
        if (key=="leave") {
            w.player.cab.y=60.;
            w.run(1);
            CHECK(car.priority() && log.calls==1 && log.activations==2);
        } else CHECK(!log.warning && !w.moves[0].mass);
    } else if (key=="disabled") {
        w.cars[0].patrol->condition=.25;
        w.flow.report_violation();
        w.run(3*hz);
        CHECK(!car.priority() && car.speed==0. && !log.calls && car.patrol->response.disabled);
    } else if (key=="stop") {
        w.player.cab={70.,10.,0.,0.};
        w.flow.report_violation();
        w.run(2*hz);
        CHECK(log.complied==1 && log.releases==1 && log.braking>100 && !car.priority());
        CHECK(!log.warning && car.speed>1.);
    } else if (key=="block") {
        w.flow.report_violation();
        w.player.cab={100.,car.cab.y,0.,0.};
        w.player.delivery_m=100.;
        w.run(7*hz);
        CHECK(car.cab.x<90. && car.speed==0.);
        CHECK(log.complied==1 && log.releases==1);
    } else CHECK(false);
}

void signal(std::string_view key) {
    World w(0,true);
    CHECK(w.add());
    const auto& car=w.cars[0];
    const auto& log=w.flow.patrols();
    const auto& traffic=w.flow.signals()[static_cast<unsigned>(SignalUser::traffic)];
    w.player.cab={78.,52.,0.,0.};
    if (key=="normal") {
        w.run(6*hz);
        CHECK(traffic.stops==1 && !traffic.crossed && car.waiting && car.cab.x<100.);
        w.run(12*hz);
        CHECK(!traffic.forbidden && traffic.crossed==1 && traffic.restarts==1);
    } else if (key=="incident" || key=="other") {
        const auto who=key=="other" ? SignalUser::rival : SignalUser::player;
        bool waiting=false;
        w.flow.observe_signals(w.route,99.,{{99.,-2.,0.,0.},{101.,-2.,0.,0.},2000.,10.,Body::car},who,waiting,&w.cars);
        w.run(1);
        CHECK(log.alerts==(who==SignalUser::player ? 1u : 0u));
        CHECK(w.flow.law().pending().lights==(who==SignalUser::player ? 830000000LL : 0LL));
        CHECK(car.priority()==(who==SignalUser::player));
    } else if (key=="cancel") {
        w.flow.report_violation();
        w.run(20);
        w.flow.clear_violation();
        w.run(6*hz);
        CHECK(!car.priority() && car.waiting && !log.crossed_red && !traffic.forbidden);
    } else {
        if (key=="wake") {
            w.run(6*hz);
            CHECK(car.waiting);
        } else CHECK(key=="pass");
        w.flow.report_violation();
        w.run(5*hz);
        CHECK(!car.waiting && car.cab.x>100. && log.crossed_red==1);
        CHECK(!traffic.crossed && !traffic.forbidden && log.calls==1);
    }
}

void junction(std::string_view key) {
    World w(1);
    const bool late=key=="occupied";
    CHECK(w.flow.place(w.cars,8,0,late ? 91. : 53.,0,10.,w.walls));
    CHECK(w.add({{1,2,55.,10.}}));
    if (key!="normal") w.flow.report_violation();
    unsigned main=0,minor=0;
    for (unsigned i=1;i<=12*hz;++i) {
        w.run(1);
        if (!main && w.cars[0].cab.x>105.) main=i;
        if (!minor && w.cars[1].cab.y>0.) minor=i;
    }
    CHECK(main && minor && !w.flow.counts().contacts);
    if (key=="priority") CHECK(minor<main && w.flow.patrols().yielded);
    else CHECK(main<minor && !w.flow.patrols().yielded);
}

void radio() {
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,40000000000ull,0,0,Product{"ITEM",0,Body::truck,5,.25,100,.8,.75}};
    auto van=session::synthetic_vehicle();
    van.slot=0;
    van.body=Body::truck;
    van.capacity={1000,10};
    auto trip=std::get<session::Delivery>(session::Delivery::create(o,road(),van));
    const std::vector<PatrolStart> grid{{0,0,50.,10.}};
    CHECK(!trip.enable_patrols({car()},{variant()},grid));
    CHECK(trip.enable_race({},{}));
    CHECK(trip.enable_traffic({car()},{variant()},0,network()));
    CHECK(trip.enable_patrols({car()},{variant()},grid));
    Radio::Peers peers;
    session::radio_peers(peers,&trip,nullptr,0);
    CHECK(peers.size()==1 && peers[0].channel==Channel::police && peers[0].revision==0x40000000u);
    CHECK(trip.press_radio(RadioKey::toggle)==Reception::ok);
    CHECK(trip.press_radio(RadioKey::call)==Reception::ok);
    CHECK(trip.press_radio(RadioKey::help)==Reception::unavailable);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        const auto key=name.substr(name.find('.')+1);
        if (name.substr(0,5)=="rule.") decision(key);
        else if (name.substr(0,5)=="call.") warning(key);
        else if (name.substr(0,6)=="place.") placement(key);
        else if (name.substr(0,5)=="road.") route(key);
        else if (name.substr(0,6)=="light.") signal(key);
        else if (name.substr(0,5)=="turn.") junction(key);
        else if (name=="radio") radio();
        else CHECK(false);
        return true;
    });
}
