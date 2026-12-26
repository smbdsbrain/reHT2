#include "atomic.hpp"
#include "check.hpp"
#include <reht2/assets/itinerary.hpp>
#include <reht2/sim/traffic.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;

const Location west{0,0,0},fork{500,0,0},east{800,0,0},north{500,300,0},beyond{900,0,0};

formats::Segment road(Location first,Location last,unsigned flags=0,unsigned kind=1) {
    formats::Segment s{};
    s.flags=flags;
    s.lanes=kind;
    s.width={12.,12.};
    s.points={first,last};
    return s;
}

assets::Catalog fixture() {
    formats::Room start{"base",{{"dumb_bg",fork,{},0},{"gate",west,{},2}}, {road(west,fork)}};
    formats::Room end{"east",{{"c",east,{},2}}, {road(fork,east)}};
    formats::Room turn{"turn",{{"side",north,{},2}}, {road(north,fork,8)}};
    formats::Room next{"next",{{"far",beyond,{},2}}, {road(east,beyond)}};
    assets::Catalog catalog{};
    catalog.dataset_id=8;
    catalog.maps.push_back({"scene",1,{"zx",{start,end,turn,next},{}}});
    return catalog;
}

TrafficNetwork build(const assets::Catalog& data,const std::string& closed={}) {
    auto result=assets::traffic_network(data,closed);
    CHECK(std::holds_alternative<TrafficNetwork>(result));
    return std::get<TrafficNetwork>(std::move(result));
}

void junction(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    rooms[0].segments[0]=road(west,{1200.,0.,0.});
    auto map=build(data);
    Itinerary route;
    route.marks={{{0,0,0},0},{{1200,0,0},1200000,12}};
    route.legs={{"base",1200000,false,0,true}};
    route.receiver=ReceivingArea{{1200.,0.,0.},1,0,7.5,2,2,200};
    route.dataset=map.dataset;
    VehicleSpec spec{};
    spec.mass_kg=1400;
    spec.body=Body::car;
    Variant row{};
    row.kind=VehicleKind::car;
    row.traffic=true;
    row.horsepower=100;
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{spec},{row},42,1));
    if (key=="binding") {
        route.dataset++;
        CHECK(!flow.connect(route,map));
        route.dataset--;
        route.legs[0].room="other";
        CHECK(!flow.connect(route,map));
        route.legs[0].room="base";
        CHECK(flow.connect(route,map) && !flow.connect(route,map));
        return;
    }
    CHECK(flow.connect(route,map));
    RoadUser player{{0.,-3.,0.,0.},5.,0.};
    std::vector<RoadCar> cars(1);
    TrafficStream::Moves moves{};
    flow.update(route,cars,1,0.,&player,1,moves,&walls);
    const auto& car=cars.front();
    CHECK(car.live() && car.route && car.shared && car.reverse && !car.delivery_m);
    CHECK(car.cab.x>=160. && car.cab.x<=320. && car.cab.y==4.5);
    if (key=="expiry") {
        player.cab.x=car.cab.x;
        flow.update(route,cars,72*hz+1,0.,&player,1,moves);
        CHECK(car.live() && car.last_near==72*hz+1);
        player.cab.x=0.;
        flow.update(route,cars,144*hz+1,0.,&player,1,moves);
        CHECK(!car.live() && flow.counts().removed==1);
        return;
    }
    const auto x=car.cab.x-2.*car.speed;
    player.cab.x=x-10.;
    player.delivery_m=90.;
    route.marks={{{x-100.,0.,0.},0},{{x,0.,0.},100000,12},{{x,1100.,0.},1200000,12}};
    if (key=="cross") {
        const auto conflict=flow.crossing(route,player,car,0);
        CHECK(conflict && *conflict>=6 && *conflict<=18);
        for (unsigned t=2;t<=3*hz;++t) {
            flow.commit(cars,moves,walls);
            flow.update(route,cars,t,90.,&player,1,moves);
        }
        CHECK(car.live() && car.cab.x<player.cab.x && !flow.crossing(route,player,car,0));
    } else if (key=="flyover") {
        for (auto& m:route.marks) m.xyz[2]=8.;
        player.cab.z=8.;
        CHECK(!flow.crossing(route,player,car,0));
    } else {
        CHECK(key=="straight");
        route.marks.back().xyz={x+1100.,0.,0.};
        CHECK(!flow.crossing(route,player,car,0));
    }
}

void priority(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    auto& room=rooms.front();
    const double level=key=="levels" ? 6. : 0.;
    const Location to=key=="shallow" ? Location{0.,20.,0.} : Location{97.,200.,level};
    room.nodes={{"east",fork,{},2},{"north",to,{},2}};
    room.segments={road(west,fork),road({97.,-203.,level},to)};
    if (key=="shallow") room.segments[1]=road({300.,-40.,0.},to);
    // Keep both crossing lanes exactly 3 m from their centrelines.
    for (auto& s:room.segments) s.width={9.,9.};
    auto map=build(data);
    TrafficPath a,b;
    CHECK(a.start(map,0,50.,0) && b.start(map,1,150.,1));
    a.prepare_lane(map,0.);
    b.prepare_lane(map,0.);
    if (key=="shallow") {
        const auto c=a.crossing(40.,12.,b,1.,10.,false);
        CHECK(c && c->clearance==16.);
    } else if (key=="levels") {
        CHECK(!a.crossing(20.,10.,b,20.,10.,true));
    } else if (key=="time") {
        CHECK(!a.crossing(5.,10.,b,40.,10.,false));
        CHECK(!a.crossing(20.,10.,b,55.,10.,false));
    } else if (key=="commit") {
        const auto c=a.crossing(38.,10.,b,30.,10.,false);
        CHECK(c && c->first_goes);
    } else if (key=="through") {
        const auto c=a.crossing(20.,10.,b,20.,10.,false,true);
        const auto reverse=b.crossing(20.,10.,a,20.,10.,true,false);
        CHECK(c && c->first_goes && reverse && !reverse->first_goes);
        const auto committed=b.crossing(38.,10.,a,30.,10.,false,false);
        CHECK(committed && committed->first_goes);
    } else if (key=="priority") {
        const auto c=a.crossing(20.,10.,b,20.,10.,true);
        CHECK(c && c->first==30. && c->second==30. && c->clearance==7. && !c->first_goes);
        const auto reverse=b.crossing(20.,10.,a,20.,10.,false);
        CHECK(reverse && reverse->first_goes);
    } else {
        CHECK(key=="release");
        double s=20.,speed=10.;
        bool yielded=false,clear=false;
        for (unsigned tick=0;tick<8*hz;++tick) {
            const double other=20.+10.*tick/hz;
            const auto c=a.crossing(s,speed,b,other,10.,true);
            const auto limit=c && !c->first_goes ? std::min(10.,stopping_limit(c->first,4.,c->clearance)) : 10.;
            speed+=std::clamp(limit-speed,-5.5/hz,1.8/hz);
            s+=speed/hz;
            if (speed<8.) yielded=true;
            if (s>=50.) { CHECK(other>58.); clear=true; }
        }
        CHECK(yielded && clear && speed>9.);
    }
}

void tight_curve(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    auto& room=rooms.front();
    const Location tip{5.,-10.,0.},exit{-12.,-10.,0.},end{-400.,-10.,0.};
    room.nodes={{"end",end,{},2}};
    room.segments={road(west,tip,6),road(exit,tip,2),road(end,exit,2)};
    for (auto& s:room.segments) s.width={14.,14.};
    if (key=="hairpin") {
        auto map=build(data);
        TrafficPath p;
        CHECK(p.start(map,0,map.links[0].length()/2,0));
        p.prepare_lane(map,0.);
        for (int step=0;step<720;++step) {
            const auto s=step/30.;
            const auto a=p.cab(s),b=p.cab(s+1./30.);
            const double advance=(b.x-a.x)*std::cos(a.yaw)+(b.y-a.y)*std::sin(a.yaw);
            CHECK(advance>.0001 && advance<.1);
        }
        CHECK(p.position(6.).link==1 && p.position(23.).link==2);
        return;
    }
    // Only the approach admits new traffic. Its midpoint starts a turn
    // inside one lane sample window, far from the observing vehicle.
    room.segments[1].flags|=16;
    room.segments[2].flags|=16;
    auto map=build(data);
    Itinerary route;
    route.marks={{west,0},{end,400000,14}};
    route.receiver=ReceivingArea{end,1,0,7.5,2,2,200};
    route.dataset=map.dataset;
    VehicleSpec spec{};
    spec.mass_kg=1400;
    spec.body=Body::car;
    Variant row{};
    row.kind=VehicleKind::car;
    row.traffic=true;
    row.horsepower=100;
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{spec},{row},42,1) && flow.connect(route,map));
    RoadUser player{{0.,-220.,0.,0.},0.,0.};
    std::vector<RoadCar> cars(1);
    TrafficStream::Moves moves{};
    const auto& car=cars.front();
    for (unsigned tick=1;tick<=6*hz;++tick) {
        flow.update(route,cars,tick,0.,&player,1,moves,&walls);
        CHECK(car.live() && car.route);
        const auto initial=car.station;
        flow.commit(cars,moves,walls);
        CHECK(car.speed>=3.9);
        CHECK(std::abs(car.station-initial-car.speed/hz)<1.e-6);
    }
    CHECK(car.route->link==2 && !flow.counts().contacts);
}

void signal_trip(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    const Location end{1500.,0.,0.};
    rooms[0].nodes={{"end",end,{},2}};
    rooms[0].segments={road(west,end)};
    auto map=build(data);
    auto& arm=map.signals.rooms["base"][0];
    arm.line=arm.distance={1,0,0,-410};
    // An approach shorter than the braking distance. The red must
    // be seen before the cab reaches the first clip plane at x=385.
    arm.bounds[0]={1,0,0,-385};
    if (key=="green") arm.code=1;
    const bool green=key=="green" || key=="bypass";
    if (key=="bypass") arm.bounds[1]={0,1,0,-5};
    Itinerary route;
    route.marks={{west,0},{end,1500000,12}};
    route.receiver=ReceivingArea{end,1,0,7.5,2,2,200};
    route.dataset=map.dataset;
    route.legs={{"base",1500000,false,0,true}};
    VehicleSpec model{};
    model.mass_kg=1400;
    model.body=Body::car;
    Variant row{};
    row.kind=VehicleKind::car;
    row.traffic=true;
    row.horsepower=120;
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{model},{row},42,1) && flow.connect(route,map));
    if (key=="preview") {
        const RoadUser before{{340.,0.,0.,0.},20.,340.};
        CHECK(flow.signal_limit(route,before,120)<17.);
        CHECK(flow.signal_limit(route,before,1900)>20.);
        CHECK(flow.signal_limit(route,{{411.,0.,0.,0.},10.,411.},120)>10.);
        return;
    }
    const RoadUser truck{{0.,-4.5,0.,0.},0.};
    std::vector<RoadCar> cars(1);
    TrafficStream::Moves moves{};
    flow.update(route,cars,1,0.,&truck,1,moves,&walls);
    flow.commit(cars,moves,walls);
    auto& car=cars.front();
    CHECK(car.live());
    if (key=="spawn") {
        // Recreate the same starting site, now only two metres from red.
        arm.line.offset=arm.distance.offset=-car.cab.x-2.;
        arm.bounds[0].offset=-car.cab.x+10.;
        TrafficStream repeat;
        CHECK(repeat.prepare(route,walls,{model},{row},42,1) && repeat.connect(route,map));
        std::vector<RoadCar> again(1);
        repeat.update(route,again,1,0.,&truck,1,moves,&walls);
        CHECK(again[0].live() && again[0].speed==0. && moves[0].speed==0.);
        return;
    }
    car.speed=car.cruise=26.;
    const auto& obs=flow.signals()[static_cast<unsigned>(SignalUser::traffic)];
    for (unsigned tick=2;tick<=24*hz;++tick) {
        flow.update(route,cars,tick,std::nullopt,nullptr,0,moves,&walls);
        flow.commit(cars,moves,walls);
        if (!green && tick<15*hz) CHECK(car.cab.x<410.);
        if (!green && tick==15*hz-1) CHECK(car.cab.x>405. && car.speed<.1);
    }
    CHECK(obs.stops==(green ? 0u : 1u) && obs.restarts==obs.stops);
    CHECK(obs.crossed==(key=="bypass" ? 0u : 1u) && !obs.forbidden);
    CHECK(car.cab.x>440.);
}

void entry(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    const Location end{1500.,0.,0.};
    rooms[0].nodes={{"end",end,{},2}};
    rooms[0].segments={road(west,end)};
    auto map=build(data);
    Itinerary route;
    route.marks={{west,0},{end,1500000,12}};
    route.receiver=ReceivingArea{end,1,0,7.5,2,2,200};
    route.dataset=map.dataset;
    VehicleSpec model{};
    model.mass_kg=1400;
    model.body=Body::car;
    Variant row{};
    row.kind=VehicleKind::car;
    row.traffic=true;
    row.horsepower=120;
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{model},{row},42,1) && flow.connect(route,map));
    RoadUser truck{{0.,-4.5,0.,0.},0.};
    std::vector<RoadCar> cars(1);
    TrafficStream::Moves moves{};
    flow.update(route,cars,1,0.,&truck,1,moves,&walls);
    flow.commit(cars,moves,walls);
    auto& car=cars.front();
    CHECK(car.live() && !car.delivery_m && !car.shared);
    const auto start=car.cab;
    const bool crossing=key=="merge" || key=="across" || key=="early" || key=="bridge";
    const bool clear=key=="bridge" || key=="early" || key=="adjacent" || key=="behind";
    car.speed=car.cruise=crossing ? 28. : 14.;
    bool slow=false,stationary=false;
    for (unsigned tick=2;tick<=15*hz;++tick) {
        const double t=static_cast<double>(tick-1)/hz;
        const double pi=3.141592653589793;
        if (crossing) {
            const auto time=key=="early" ? .75 : 3.5;
            const auto height=key=="bridge" ? 6. : 0.;
            const auto travelled=8.*(t-time);
            if (key=="merge" && travelled>=0.)
                truck={{start.x+98.+travelled,start.y,height,0.},8.};
            else truck={{start.x+98.,start.y+travelled,height,pi/2},8.};
        } else {
            const auto gap=key=="behind" ? -20. : 40.;
            const auto y=key=="tail" ? 6. : key=="adjacent" ? 5. : 1.5;
            truck={{start.x+gap,start.y+y,0.,key=="tail" ? pi/2 : key=="adjacent" ? pi : pi*.75},0.};
            if (t>7.) truck.cab.y+=10.;
        }
        flow.update(route,cars,tick,std::nullopt,&truck,1,moves,&walls);
        flow.commit(cars,moves,walls);
        CHECK(car.live());
        if (car.speed+.1<car.cruise) slow=true;
        if (car.speed<.1) stationary=true;
        if (!clear) {
            const double dx=car.cab.x-truck.cab.x,dy=car.cab.y-truck.cab.y;
            const double c=std::cos(truck.cab.yaw),s=std::sin(truck.cab.yaw);
            const double rear=std::clamp(-(c*dx+s*dy),0.,6.4);
            CHECK(std::hypot(dx+c*rear,dy+s*rear)>2.2);
        }
    }
    CHECK(slow!=clear);
    if (!crossing && !clear) CHECK(stationary && car.cab.x>start.x+50.);
    if (crossing) CHECK(car.cab.x>start.x+120.);
}

void joining(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(2);
    const auto start=key=="shallow" ? Location{0.,-62.,0.} : Location{0.,-125.,0.};
    rooms[0].segments.push_back(road(start,fork));
    auto map=build(data);
    TrafficPath a,b;
    CHECK(a.start(map,0,400.,1) && b.start(map,1,map.links[1].length()-100.,1));
    a.prepare_lane(map,0.);
    b.prepare_lane(map,0.);
    if (key=="shallow") {
        const auto m=a.merge(55.,10.,b,55.,10.,true);
        CHECK(m && m->clearance>=38.);
        const auto n=b.merge(55.,10.,a,55.,10.,false);
        CHECK(n && n->clearance==m->clearance && n->first_goes!=m->first_goes);
    } else if (key=="parallel") {
        CHECK(!a.crossing(55.,10.,b,55.,10.,true));
        const auto m=a.merge(55.,10.,b,55.,10.,true);
        CHECK(m && std::abs(m->first-45.)<1.e-6 && std::abs(m->second-45.)<1.e-6 && m->first_goes);
        const auto n=b.merge(55.,10.,a,55.,10.,false);
        CHECK(n && !n->first_goes);
    } else if (key=="first") {
        const auto m=a.merge(79.,10.,b,60.,10.,false,false);
        CHECK(m && m->first_goes);
        const auto n=a.merge(60.,10.,b,60.,10.,true,false);
        CHECK(n && !n->first_goes);
    } else if (key=="tail") {
        const auto m=a.merge(110.,10.,b,83.,10.,false);
        CHECK(m && m->first_goes && m->first<0.);
        CHECK(!a.merge(117.,10.,b,83.,10.,false));
    } else if (key=="queue") {
        CHECK(!a.merge(80.,10.,a,55.,10.,true));
        CHECK(!a.merge(0.,10.,b,95.,10.,true));
        CHECK(!a.merge(108.,10.,b,105.,10.,true));
    } else {
        CHECK(key=="release");
        double s=35.,v=10.;
        bool slowed=false;
        for (unsigned tick=0;tick<14*hz;++tick) {
            const auto first=35.+10.*tick/hz;
            const auto m=a.merge(first,10.,b,s,v,true);
            CHECK(!m || m->first_goes);
            const auto target=m ? std::min(10.,stopping_limit(m->second,4.,m->clearance)) : 10.;
            v+=std::clamp(target-v,-5.5/hz,1.8/hz);
            s+=v/hz;
            if (v<2.) slowed=true;
            if (s>=100.) CHECK(first>116.);
        }
        CHECK(slowed && s>100. && v>7.);
    }
}

void pass_zone(std::string_view key) {
    auto data=fixture();
    auto map=build(data);
    auto& link=map.links.front();
    TrafficPath p;
    CHECK(p.start(map,0,180.,1));
    p.prepare_lane(map,0.);
    Fences walls;
    CHECK(p.pass_zone(map,0.,250.,20.,&walls)==PassBlock::clear);
    CHECK(p.pass_zone(map,0.,0.,20.,&walls)==PassBlock::distance);
    if (key=="junction") {
        CHECK(link.junction_b && !link.junction_a && p.pass_zone(map,0.,310.,20.,&walls)==PassBlock::junction);
        return;
    }
    if (key=="solid") link.no_passing=true;
    else if (key=="narrow") link.width=9.9;
    else if (key=="yard") link.flags|=16;
    else if (key=="wall") CHECK(walls.build({{{280.,-1.,0.},{280.,1.,0.}}}));
    else if (key=="bridge") {
        CHECK(walls.build({{{280.,-1.,6.},{280.,1.,6.}}}));
        CHECK(p.pass_zone(map,0.,250.,20.,&walls)==PassBlock::clear);
        return;
    } else if (key=="bend" || key=="crest") {
        const auto mid=key=="bend" ? Location{280.,110.,0.} : Location{280.,0.,35.};
        link.marks.insert(link.marks.begin()+1,{mid,280.});
        CHECK(p.start(map,0,180.,1));
        p.prepare_lane(map,0.);
    } else if (key=="end") {
        CHECK(p.start(map,1,100.,1));
        p.prepare_lane(map,0.);
    } else CHECK(false);
    CHECK(p.pass_zone(map,0.,250.,20.,&walls)!=PassBlock::clear);
}

void passing(std::string_view key) {
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    rooms.resize(1);
    const Location end{2000.,0.,0.};
    rooms[0].nodes={{"end",end,{},2}};
    rooms[0].segments={road(west,end)};
    auto map=build(data);
    if (key=="solid") map.links[0].no_passing=true;
    Itinerary route;
    route.marks={{west,0},{end,2000000,12}};
    route.legs={{"base",2000000,false,0,true}};
    route.receiver=ReceivingArea{end,1,0,7.5,2,2,200};
    route.dataset=map.dataset;
    VehicleSpec model{};
    model.mass_kg=1400;
    model.body=Body::car;
    Variant row{};
    row.kind=VehicleKind::car;
    row.traffic=true;
    row.horsepower=120;
    Fences walls;
    TrafficStream flow;
    CHECK(flow.prepare(route,walls,{model},{row},42,2) && flow.connect(route,map));
    RoadUser player{{0.,-4.5,0.,0.},0.,0.};
    std::vector<RoadCar> cars(2);
    TrafficStream::Moves moves{};
    flow.update(route,cars,1,0.,&player,1,moves,&walls);
    flow.commit(cars,moves,walls);
    CHECK(cars[0].live() && cars[1].live());
    auto& a=cars[cars[0].cab.x<cars[1].cab.x ? 0 : 1];
    auto& b=cars[&a==&cars[0] ? 1 : 0];
    b.speed=b.cruise=key=="stopped" ? 0. : 10.;
    a.speed=16.;
    a.cruise=key=="equal" ? 11. : 23.;
    unsigned signalled=0,moved=0,right=0,back=0,held=0;
    bool injected=false;
    const auto& count=flow.counts();
    for (unsigned tick=2;tick<=32*hz;++tick) {
        const auto before=a.cab;
        RoadUser obstacle{{a.cab.x+180.,4.5,0.,3.141592653589793},20.};
        if (key=="rear") obstacle={{a.cab.x-25.,-.5,0.,0.},31.};
        if (key=="bridge") obstacle.cab.z=30.;
        if (key=="reserved") obstacle={{a.cab.x+68.,-4.5,0.,0.},10.};
        if (key=="gone" && !injected && a.pass.phase==PassPhase::alongside) {
            b.revision+=10;
            injected=true;
        }
        if (key=="abort" && a.pass.offset()>1.) injected=true;
        if (key=="withdraw" && a.pass.active()) injected=true;
        bool occupied=key=="rear" || key=="opposite" || key=="reserved" || key=="bridge" ||
                      ((key=="abort" || key=="withdraw") && injected);
        if (key=="wait" && a.pass.phase==PassPhase::alongside && a.cab.x-b.cab.x>10. && held<2*hz) {
            obstacle={{a.cab.x,-4.5,0.,0.},a.speed};
            occupied=true;
            ++held;
        }
        flow.update(route,cars,tick,std::nullopt,&obstacle,occupied ? 1 : 0,moves,&walls);
        flow.commit(cars,moves,walls);
        CHECK(a.live() && b.live() && !count.contacts);
        CHECK(std::abs(a.cab.y-before.y)<=2.01/hz && a.cab.y>=-4.501 && a.cab.y<=-.499);
        CHECK(std::abs(a.cab.y+4.5-a.pass.offset())<.00001);
        CHECK(count.pass_started==count.pass_completed+count.pass_cancelled+(a.pass.active() ? 1u : 0u));
        if (a.pass.signal()>0 && !signalled) signalled=tick;
        if (a.cab.y> -4.5 && !moved) moved=tick;
        if (a.pass.signal()<0 && !right) right=tick;
        if (a.cab.y<before.y && !back) back=tick;
        if (key=="wait" && occupied) CHECK(a.pass.phase==PassPhase::alongside);
        if (a.pass.phase==PassPhase::moving_right) CHECK(std::abs(a.cab.x-b.cab.x)>14.);
        if (count.pass_completed || count.pass_cancelled) break;
    }
    if (key=="rear" || key=="opposite" || key=="equal" || key=="reserved" || key=="solid") {
        CHECK(!signalled && !count.pass_started && !moved && b.cab.x>a.cab.x+10.);
        if (key!="equal") CHECK(count.pass_blocked);
        return;
    }
    CHECK(signalled && !a.pass.active() && a.pass.signal()==0 && a.cab.y== -4.5);
    if (key=="withdraw") {
        CHECK(injected && !moved && count.pass_cancelled==1);
        return;
    }
    CHECK(moved>=signalled+hz/2 && right>moved && back>=right+hz/2);
    if (key=="abort" || key=="gone") {
        CHECK(injected && count.pass_cancelled==1 && !count.pass_completed);
        if (key=="abort") CHECK(a.cab.x<b.cab.x-10.);
        return;
    }
    CHECK(key=="clear" || key=="bridge" || key=="wait" || key=="stopped");
    if (key=="wait") CHECK(held==2*hz);
    CHECK(count.pass_completed==1 && a.cab.x>b.cab.x+15. && !count.pass_cancelled);
}

void test(std::string_view key) {
    if (key.substr(0,7)=="signal.") return signal_trip(key.substr(7));
    if (key.substr(0,6)=="entry.") return entry(key.substr(6));
    if (key.substr(0,6)=="merge.") return joining(key.substr(6));
    if (key.substr(0,5)=="zone.") return pass_zone(key.substr(5));
    if (key.substr(0,5)=="pass.") return passing(key.substr(5));
    if (key=="hairpin" || key=="unstuck") {
        tight_curve(key);
        return;
    }
    if (key=="shallow" || key=="through" || key=="priority" || key=="levels" || key=="time" || key=="commit" || key=="release") {
        priority(key);
        return;
    }
    if (key=="binding" || key=="cross" || key=="flyover" || key=="straight" || key=="expiry") {
        junction(key);
        return;
    }
    auto data=fixture();
    auto& rooms=data.maps[0].way.rooms;
    auto map=build(data);
    TrafficPath p;
    if (key=="select") {
        CHECK(map.dataset==8 && map.links.size()==4 && map.goals.size()==4);
        CHECK(map.goals.front().node==1 && map.goals[1].point==east && map.goals[2].node==3);
        rooms[0].nodes.push_back({"orphan",{0,20,0},{},2});
        CHECK(std::holds_alternative<base::Diagnostic>(assets::traffic_network(data)));
        for (auto& room:rooms) room.nodes.clear();
        CHECK(std::holds_alternative<base::Diagnostic>(assets::traffic_network(data)));
    } else if (key=="fork") {
        CHECK(p.start(map,0,460.,2));
        CHECK(p.length()==340 && p.links()==2 && p.position(39.).link==0);
        const auto turn=p.position(40.);
        CHECK(turn.link==2 && !turn.forward && turn.goal==3 && turn.along==300.);
        CHECK(p.position(140.).along==200. && p.position(800.).along==0.);
        CHECK(p.start(map,0,460.,1) && p.position(140.).link==1);
    } else if (key=="reverse") {
        CHECK(p.start(map,1,80.,0) && !p.position(0).forward && p.length()==580.);
        CHECK(p.position(160).along==420. && !p.position(160).forward);
        p.prepare_lane(map,0.);
        const auto cab=p.cab(120.);
        CHECK(cab.y==4.5 && cab.x==460. && std::cos(cab.yaw)<-.999);
    } else if (key=="direction") {
        CHECK(!p.start(map,2,100.,0));
        CHECK(p.start(map,2,100.,2) && !p.position(0).forward);
        rooms[2].segments[0].flags=4;
        map=build(data);
        CHECK(!p.start(map,0,20.,2) && p.start(map,2,20.,0));
        rooms[2].segments[0].flags=64;
        map=build(data);
        CHECK(!p.start(map,2,100.,2) && !p.start(map,2,100.,0));
    } else if (key=="closure") {
        map=build(data,"east");
        CHECK(map.closed=="east" && map.links.size()==3 && map.goals.size()==3);
        CHECK(map.goals[1].node==3 && map.goals[2].node==4);
        CHECK(!p.start(map,0,250.,2) && p.start(map,0,250.,1));
        CHECK(std::holds_alternative<base::Diagnostic>(assets::traffic_network(data,"gone")));
    } else if (key=="weight") {
        rooms[1].segments[0].lanes=3;
        const Location extra{650,150,0};
        rooms[3].segments.push_back(road(fork,extra));
        rooms[3].segments.push_back(road(extra,east));
        map=build(data);
        CHECK(p.start(map,0,490.,1) && p.position(50.).link==4);
        CHECK(std::abs(p.length()-10.-std::sqrt(2.)*300.)<.001);
    } else if (key=="cycle") {
        auto& next=map.goals[1].next;
        next[map.links[0].b].cost=0.;
        CHECK(!p.start(map,0,100.,1));
        next[map.links[0].b].cost=500.;
        next[map.links[0].b].link=0;
        CHECK(!p.start(map,0,100.,1));
    } else if (key=="bad") {
        CHECK(!p.start(map,9,10.,0) && !p.start(map,0,10.,9));
        CHECK(!p.start(map,0,-1.,0) && !p.start(map,0,501.,0));
        CHECK(!p.start(map,0,std::numeric_limits<double>::quiet_NaN(),0));
        CHECK(!p.extend(map,1) && !p.project(map,west));
        map.links[1].marks[0].xyz[2]=.1;
        CHECK(!p.start(map,0,200.,1));
    } else if (key=="extend") {
        CHECK(p.start(map,0,400.,1));
        p.prepare_lane(map,380.);
        const auto cab=p.cab(380.);
        CHECK(p.extend(map,3) && p.length()==500.);
        CHECK(p.position(399.999).goal==2 && p.position(400.).goal==4 && p.position(400.).link==3);
        p.prepare_lane(map,380.);
        CHECK(cab.x==p.cab(380.).x && cab.y==p.cab(380.).y);
    } else if (key=="uturn") {
        CHECK(p.start(map,0,350.,1));
        CHECK(!p.extend(map,1) && !p.extend(map,0) && !p.extend(map,2));
        CHECK(p.links()==2 && p.length()==450.);
        map.goals[3].point[2]=20.;
        CHECK(!p.extend(map,3) && p.links()==2 && p.length()==450.);
    } else if (key=="headway") {
        CHECK(p.start(map,0,440.,2));
        CHECK(p.headway(0.,{2,3,false,280.})==80.);
        CHECK(!p.headway(0.,{2,3,false,250.}));
        CHECK(!p.headway(0.,{2,3,true,280.}));
        CHECK(!p.headway(0.,{1,2,true,10.}));
        CHECK(!p.headway(80.,{2,3,false,299.}));
    } else if (key=="curve") {
        CHECK(p.start(map,0,100.,2));
        p.prepare_lane(map,150.);
        CHECK(p.limit(390.)<p.limit(300.) && p.limit(400.)<8.);
        CHECK(p.cab(350.).y<0. && p.cab(440.).x>500.);
        for (double d=387.;d<412.;d+=.2) {
            const auto a=p.cab(d), b=p.cab(d+.2);
            CHECK(std::hypot(b.x-a.x,b.y-a.y)<.5);
        }
    } else if (key=="refresh") {
        CHECK(p.start(map,0,100.,1));
        p.prepare_lane(map,0.);
        const auto cab=p.cab(180.);
        p.prepare_lane(map,180.);
        CHECK(p.cab(180.).x==cab.x && p.cab(180.).y==cab.y && p.cab(180.).yaw==cab.yaw);
        CHECK(p.limit(1.)==0 && p.limit(180.)>25.);
    } else if (key=="near") {
        CHECK(p.start_near(map,{125.,0.,12.},1)==12.);
        CHECK(!p.start_near(map,{125.,0.,12.01},1));
        CHECK(!p.start_near(map,{125.,0.,1.},17));
        CHECK(p.length()==675. && p.position(0).along==125.);
        CHECK(p.start_near(map,west,1) && std::abs(p.length()-800.)<.001);
    } else if (key=="bridge") {
        rooms[2].segments.push_back(road({0,0,8},{500,0,8}));
        map=build(data);
        CHECK(!p.start_near(map,{10,0,7},1));
        CHECK(p.start_near(map,{10,0,1},1)==1.);
        CHECK(p.project(map,{100,0,8})->miss==8.);
    } else if (key=="score") {
        CHECK(p.start(map,0,415.,2));
        const auto a=p.project(map,{503.,70.,4.});
        CHECK(a && std::abs(a->station-155.)<1e-8 && std::abs(a->miss-5.)<1e-8);
        const auto b=p.project(map,{400.,0.,0.});
        CHECK(b && b->station<1e-8 && std::abs(b->miss-15.)<1e-8);
        CHECK(p.project(map,east)->miss==300. && p.position(86).link==2);
    } else if (key=="seam") {
        rooms[1].segments[0].points.front()[0]+=.00003;
        map=build(data);
        CHECK(p.start(map,0,490.,1) && p.links()==2);
        rooms[1].segments[0].points.front()[0]+=.001;
        CHECK(!p.start(build(data),0,490.,1));
    } else if (key=="curve3d") {
        auto& s=rooms[0].segments[0];
        s.flags=1;
        s.points={west,{100,100,10},{400,100,10},fork};
        map=build(data);
        CHECK(p.start_near(map,{250.,75.,7.5},1)==0.);
        CHECK(std::abs(p.project(map,fork)->station-map.links[0].length()*.5)<.001);
    } else if (key=="brake") {
        CHECK(stopping_limit(12.,3.,12.)==0. && stopping_limit(5.,3.,12.)==0.);
        CHECK(stopping_limit(66.,3.,12.)==18. && stopping_limit(50.,3.,12.)<18.);
        CHECK(stopping_limit(100.,-1.,12.)==0.);
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view key) {
    test(key);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
