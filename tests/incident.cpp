#include "atomic.hpp"
#include "store.hpp"
#include <reht2/assets/itinerary.hpp>
#include <reht2/sim/race.hpp>
#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using namespace fixture;

void decode(std::string_view fault) {
    Bytes b{'b','3','d',0};
    const auto push=[&](std::uint32_t x){ append(b,word(x)); };
    const auto value=[&](float x){ push(0); put_float(b,b.size()-4,x); };
    const auto node=[&](unsigned kind,std::string_view name="") {
        push(333);
        b.insert(b.end(),name.begin(),name.end());
        b.resize(b.size()+32-name.size());
        push(kind);
    };
    for (auto v:{0u,6u,1u,7u,0u,0u,111u}) push(v);
    node(19,"room_s");
    push(1);
    node(9);
    append(b,Bytes(16));
    value(0); value(0); value(fault=="plane" ? 1.f : -1.f); value(9);
    push(1);
    node(13,"water_s");
    append(b,Bytes(16));
    push(16);
    push(fault=="parameter" ? 1u : 0u);
    push(fault=="count" ? 0u : 1u);
    value(fault=="nan" ? std::numeric_limits<float>::quiet_NaN() : fault=="offset" ? 10.f : 9.f);
    for (auto v:{555u,555u,555u,222u}) push(v);
    const auto size=static_cast<std::uint32_t>(b.size()/4);
    put(b,4,size);
    put(b,20,size-7);
    Store files({{"env/s.b3d",b}});
    assets::Catalog catalog{};
    catalog.maps.push_back({"env/s.way",0,{"s",{{"room_s",{},{}}},{}}});
    RoadWater water;
    water.rooms["prior"]={};
    const auto result=assets::route_fences(files,catalog,{},nullptr,{"room_s"},nullptr,&water);
    if (fault=="static") {
        CHECK(std::holds_alternative<std::vector<Fence>>(result));
        CHECK(water.rooms.size()==1 && water.submerged("room_s",{0.,0.,8.999}));
    } else {
        CHECK(std::holds_alternative<base::Diagnostic>(result));
        CHECK(water.rooms.size()==1 && water.rooms.count("prior"));
    }
}

void back(std::string_view key) {
    Backout driver;
    for (unsigned i=0;i<602;++i) CHECK(!driver.step(1.999,true,true));
    if (key=="limit" || key=="reset" || key=="signal") {
        CHECK(!driver.step(key=="limit" ? 2. : 0.,key!="signal",key!="reset"));
        CHECK(!driver.sampled && !driver.step(0.,true,true));
        return;
    }
    CHECK(driver.step(0.,true,true) && driver.remaining==359);
    using Pedal=Backout::Pedal;
    if (key=="start") CHECK(!driver.sampled && driver.pedal==Pedal::throttle);
    else if (key=="obstacle") {
        CHECK(!driver.step(-1.,true,false) && driver.pedal==Pedal::neutral);
        CHECK(!driver.step(0.,true,true));
    } else if (key=="end") {
        for (unsigned i=1;i<360;++i) CHECK(driver.step(-2.,true,true));
        CHECK(!driver.remaining && !driver.step(0.,true,true));
    } else if (key=="brake") {
        CHECK(driver.step(-8.,true,true) && driver.pedal==Pedal::throttle);
        CHECK(driver.step(-8.001,true,true) && driver.pedal==Pedal::brake);
    } else if (key=="throttle") {
        CHECK(driver.step(-9.,true,true));
        CHECK(driver.step(-4.,true,true) && driver.pedal==Pedal::brake);
        CHECK(driver.step(-3.999,true,true) && driver.pedal==Pedal::throttle);
    } else {
        CHECK(key=="fade");
        driver.remaining=60;
        CHECK(driver.step(-4.001,true,true) && driver.pedal==Pedal::brake);
    }
}

struct Scene {
    TrafficStream flow;
    Itinerary road;
    Fences walls;
    std::vector<RoadCar> cars{2};
    RoadUser users[3]={{{36.,-4.5,0.}},{{112.,-4.5,0.},0.,112.},{{62.,-4.5,0.}}};
    unsigned tick=0;

    explicit Scene(std::string_view key) {
        TrafficNetwork m;
        TrafficLink link;
        link.a=0; link.b=1; link.flags=4;
        link.width=12.;
        link.room="track";
        link.no_passing=key=="held";
        const Location end{1500.,0.,0.};
        link.marks={{{0.,0.,0.},0.},{end,1500.}};
        m.links.push_back(link);
        TrafficGoal goal;
        goal.vertex=1;
        goal.point=end;
        goal.node=7;
        goal.next={{1500.,0,true},{0.}};
        m.goals.push_back(goal);
        if (key=="remove" || key=="remote" || key=="dry") {
            WaterZone w;
            w.level=key=="dry" ? 0. : 1.;
            m.water.rooms["track"].push_back(w);
        }
        road.marks={{{0.,0.,0.},0},{end,1500000,12.}};
        road.receiver=ReceivingArea{end};
        road.legs={{"track",1500000,false,0,true}};
        VehicleSpec tech{};
        tech.body=Body::car;
        tech.mass_kg=980.;
        Variant v{};
        v.kind=VehicleKind::car;
        v.traffic=true;
        v.id=1;
        v.horsepower=160;
        if (key=="intersection" || key=="cautious" || key=="overpass") {
            const double level=key=="overpass" ? 6. : 0.;
            TrafficLink crossing=link;
            crossing.a=2;
            crossing.b=3;
            crossing.room="minor";
            crossing.marks={{{100.,-109.,level},0.},{{100.,1391.,level},1500.}};
            m.links.push_back(crossing);
            TrafficGoal second;
            second.vertex=3;
            second.point=crossing.marks.back().xyz;
            second.node=8;
            second.next={{},{},{1500.,1,true},{0.}};
            m.goals.push_back(second);
            CHECK(flow.prepare(road,walls,{tech},{v},4,2) && flow.connect(road,std::move(m)));
            const double entry=key=="cautious" ? 4. : 20.;
            CHECK(flow.place(cars,1,0,94.5,0,entry,walls));
            CHECK(flow.place(cars,1,1,94.5,1,entry,walls));
            run(20*hz,1);
            const auto& c=flow.incidents();
            if (key=="intersection") {
                CHECK(c.pairs && c.episodes==1 && c.last.first==1 && c.last.second==2 && !c.barriers);
                CHECK(c.last.first_dv>10. && c.last.second_dv>10.);
                CHECK(c.stops==2 && c.resumed==2);
            } else CHECK(!c.pairs && !c.stops && !c.resumed);
            CHECK(cars[0].live() && cars[1].live() && !flow.counts().removed);
            CHECK(cars[0].cab.x>130. && cars[1].cab.y>25.);
            return;
        }
        if (key=="observer" || key=="player" || key=="paid") {
            Race race;
            CHECK(!race.place_traffic(1,0,80.,0,0.));
            CHECK(race.prepare(road,{}, {}, {}, {}, {},3600));
            CHECK(race.enable_traffic(road,{tech},{v},4,2,std::move(m)));
            CHECK(race.place_traffic(1,0,80.,0,0.) && race.place_traffic(1,0,53.,0,20.));
            const bool hit=key=="player";
            auto p=race.flow()[1].cab;
            p.x=hit ? 63. : 36.;
            Motion observer{p,p,6500.,0.,Body::truck};
            for (unsigned t=1;t<=1500;++t) {
                CHECK(race.step(road,t,key=="paid" ? nullptr : &observer,hit ? 63000 : 36000));
                if (hit && race.collisions()) break;
                CHECK(!race.damage_speed() && observer.speed==0.);
                CHECK(!race.place_traffic(1,0,100.,0,1.));
            }
            if (hit) {
                CHECK(race.collisions()==1 && race.damage_speed()>0.);
                CHECK(race.impacts().size()==1 && race.impacts()[0].kind==ContactKind::traffic);
                CHECK(!race.stream()->incidents().pairs);
            } else {
                CHECK(!race.collisions() && race.impacts().empty());
                CHECK(race.stream()->incidents().pairs==1 && race.stream()->incidents().resumed==2);
            }
            return;
        }
        CHECK(flow.prepare(road,walls,{tech},{v},4,2) && flow.connect(road,std::move(m)));
        const auto speed=key=="miss" ? 13. : key=="soft" ? 19.6 : 20.;
        const auto front=[&]{ return flow.place(cars,1,0,80.,0,0.,walls); };
        const auto rear=[&]{ return flow.place(cars,1,0,53.,0,speed,walls); };
        if (key=="reverse_order") CHECK(rear() && front());
        else CHECK(front() && rear());
        users[0].cab.y=users[1].cab.y=users[2].cab.y=cars[0].cab.y;
    }

    void run(unsigned until,unsigned n=2) {
        while (tick<until) {
            TrafficStream::Moves moves{};
            flow.update(road,cars,++tick,n ? std::optional<double>{users[0].cab.x} : std::nullopt,users,n,moves,&walls);
            for (auto& m:moves) if (m.mass) {
                for (unsigned i=0;i<n;++i) {
                    const auto& p=users[i].cab;
                    Motion stop{p,p,10000.,0.,Body::truck};
                    CHECK(!collide(stop,m));
                }
            }
            flow.commit(cars,moves,walls);
            const auto& tally=flow.incidents();
            CHECK(tally.pairs+tally.barriers==flow.counts().contacts);
        }
    }
};

void water(std::string_view key) {
    RoadWater levels;
    WaterZone w;
    w.level=10.;
    levels.rooms["s"].push_back(w);
    auto& z=levels.rooms.at("s")[0];
    if (key=="boundary") {
        CHECK(levels.submerged("s",{0.,0.,9.99}) && !levels.submerged("s",{0.,0.,10.}));
        CHECK(!levels.submerged("other",{0.,0.,-50.}));
    } else if (key=="lower") {
        levels.lower=true;
        CHECK(levels.submerged("s",{0.,0.,8.99}) && !levels.submerged("s",{0.,0.,9.}));
    } else if (key=="side") {
        z.bound=SignalPlane{1.,0.,0.,-5.};
        CHECK(levels.submerged("s",{5.,0.,0.}) && !levels.submerged("s",{4.99,0.,0.}));
        z.negative=true;
        CHECK(!levels.submerged("s",{5.,0.,0.}) && levels.submerged("s",{4.99,0.,0.}));
    } else if (key=="switch") {
        z.selector="flood";
        z.frame=1;
        CHECK(!levels.submerged("s",{}));
        levels.frames["flood"]=1;
        CHECK(levels.submerged("s",{}));
    } else {
        Scene s(key);
        if (key=="remote") s.run(1,0);
        else s.run(1);
        const auto removed=key=="remove";
        CHECK(s.flow.incidents().submerged==(removed ? 2u : 0u));
        CHECK(s.flow.counts().removed==(removed ? 2u : 0u));
        CHECK(s.cars[0].live()!=removed && s.cars[1].live()!=removed);
        CHECK(!s.flow.incidents().withdrawn && !s.flow.incidents().pairs);
    }
}

void crash(std::string_view key) {
    Scene s(key);
    if (key=="intersection" || key=="cautious" || key=="overpass") return;
    if (key=="observer" || key=="player" || key=="paid") return;
    const auto& info=s.flow.incidents();
    const auto& front=s.cars[0];
    const auto& rear=s.cars[1];
    using Phase=RoadRecovery::Phase;
    if (key=="wall") {
        CHECK(s.walls.build({{{70.,-10.,0.},{70.,10.,0.}}}));
        s.run(420,1);
        CHECK(info.barriers && !info.pairs && !info.last.tick && !rear.recovery.active());
        return;
    }
    if (key=="miss" || key=="soft") {
        s.run(1000,1);
        CHECK(info.pairs==(key=="soft" ? 1u : 0u) && !info.stops);
        CHECK(!front.recovery.active() && !rear.recovery.active());
        return;
    }
    if (key=="unobserved") {
        s.run(1500,0);
        CHECK(info.pairs==1 && info.resumed==2 && !info.submerged);
        return;
    }
    s.run(260);
    CHECK(info.pairs==1 && info.last.tick>0 && info.last.tick<=260);
    CHECK(info.last.first==1 && info.last.second==2 && info.last.impulse>0.);
    CHECK(info.last.first_dv==info.last.second_dv && info.last.first_dv>2.);
    CHECK(front.recovery.partner==2 && rear.recovery.partner==1);
    CHECK(std::abs(front.speed-rear.speed)<.001);
    if (key=="pair" || key=="reverse_order") {
        CHECK(front.recovery.phase==Phase::braking && rear.recovery.phase==Phase::braking);
        CHECK((front.cab.x<rear.cab.x)==(key=="reverse_order"));
        return;
    }
    s.run(480);
    CHECK(info.stops==2 && !rear.speed && !front.speed && !s.flow.counts().removed);
    const auto initial=rear.station;
    if (key=="stop") CHECK(rear.recovery.phase==Phase::stopped);
    else if (key=="wait") {
        s.run(960);
        CHECK(rear.station==initial && !info.backouts);
    } else if (key=="resume") {
        s.run(2400,1);
        CHECK(info.resumed==2 && !info.backouts && rear.station>initial+100.);
    } else if (key=="reverse") {
        s.run(1200);
        CHECK(info.backouts==1 && rear.speed<0 && rear.station<initial && rear.cab.x<53.+initial);
    } else if (key=="blocked" || key=="bridge" || key=="interrupt") {
        if (key=="interrupt") s.run(1140);
        if (key=="bridge") s.users[2].cab.z=5.;
        s.users[2].cab.x=rear.cab.x-11.;
        s.run(1320,3);
        if (key=="blocked") CHECK(rear.station==initial && !info.backouts);
        if (key=="bridge") CHECK(info.backouts==1 && rear.speed<0.);
        if (key=="interrupt") CHECK(info.backouts==1 && info.interrupted==1 && !rear.speed);
    } else if (key=="tail") {
        CHECK(s.walls.build({{{rear.cab.x-2.,-10.,0.},{rear.cab.x-2.,10.,0.}}}));
        s.run(1260);
        CHECK(rear.station==initial && !info.backouts && !info.barriers);
    } else if (key=="station") {
        s.run(1600);
        CHECK(rear.station>=0. && std::abs(rear.cab.x-(53.+rear.station))<.001);
        CHECK(std::abs(rear.route->along-(53.+rear.station))<.001);
    } else if (key=="held") {
        s.run(72*hz+30);
        CHECK(!info.submerged && front.live() && rear.live() && !s.flow.counts().removed);
    } else if (key=="repeat") {
        s.run(1800);
        s.run(3600,1);
        CHECK(s.flow.counts().contact_ticks==1 && info.pairs==1 && info.resumed==2);
    } else {
        CHECK(key=="leave" || key=="return" || key=="removed");
        s.users[0].cab.x=key=="removed" ? -750. : -260.;
        s.run(561);
        CHECK(!front.local && !rear.local);
        if (key=="removed") {
            CHECK(info.withdrawn==2 && !info.submerged && !rear.live() && !front.live());
            s.users[0].cab.x=36.;
            s.run(1200);
            for (const auto& c:s.cars) CHECK(!c.live() || (c.revision>2 && !c.recovery.active()));
            return;
        }
        CHECK(front.live() && rear.live() && !info.withdrawn);
        if (key=="return") {
            s.users[0].cab.x=36.;
            s.run(1500,1);
            CHECK(front.local && rear.local && front.revision==1 && rear.revision==2);
            CHECK(info.resumed==2 && !info.withdrawn);
        }
    }
    CHECK(!info.barriers && info.pairs==1);
}
} // namespace

static bool run_case(std::string_view name) {
    if (name.substr(0,5)=="data.") decode(name.substr(5));
    else if (name.substr(0,6)=="water.") water(name.substr(6));
    else if (name.substr(0,5)=="back.") back(name.substr(5));
    else if (name.substr(0,6)=="crash.") crash(name.substr(6));
    else CHECK(false);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
