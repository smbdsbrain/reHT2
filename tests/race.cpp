#include "atomic.hpp"
#include "check.hpp"

#include <reht2/session/delivery.hpp>
#include <reht2/sim/steering.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using sim::Motion;
using sim::Fences;
using sim::Entrant;

constexpr double pi=3.14159265358979323846;
bool close(double x,double y) { return std::abs(x-y)<1e-7; }
Fence fence(double x,double z=0) { return {{x,-10,z},{x,10,z}}; }
Motion forward(double x=0,double v=12,double mass=5000) {
    return {{x,0,0},{x+v/hz,0,0},mass,v};
}

void wall_test(std::string_view name) {
    Fences walls;
    CHECK(walls.build({fence(1.28)}));
    auto a=forward();
    if (name=="head") {
        auto hit=walls.resolve(a);
        CHECK(hit && close(hit.time,.5) && close(hit.x,1.28));
        CHECK(close(hit.nx,-1) && close(hit.ny,0) && close(hit.impulse,60000));
        CHECK(close(a.to.x,.05) && a.speed==0);
    } else if (name=="sweep") {
        CHECK(walls.build({fence(34),fence(31),fence(31)}));
        a.to.x=45;
        CHECK(close(walls.resolve(a).x,31) && close(a.to.x,31-1.23));
    } else if (name=="slide") {
        a.from.yaw=a.to.yaw=pi/4;
        a.to.y=.1;
        a.speed=std::sqrt(288.);
        CHECK(walls.resolve(a) && close(a.speed,12) && close(a.to.x,.05) && close(a.to.y,.1));
    } else if (name=="corner") {
        CHECK(walls.build({fence(1.28),{{-10,1.31,0},{10,1.31,0}}}));
        a.from.yaw=a.to.yaw=pi/4;
        a.to.y=.1;
        CHECK(walls.resolve(a) && close(a.to.x,.05) && close(a.to.y,.08));
    } else if (name=="escape") {
        a=forward(.05,-12);
        CHECK(!walls.resolve(a) && a.to.x<0);
        a=forward(.05,0);
        a.to.y=.1;
        CHECK(!walls.resolve(a));
    } else if (name=="end") {
        CHECK(walls.build({{{1.1,.7,0},{1.1,4,0}}}));
        auto hit=walls.resolve(a);
        CHECK(hit && hit.nx<0 && hit.ny<0 && close(hit.y,.7));
    } else if (name=="miss") {
        CHECK(walls.build({{{1.1,1.24,0},{1.1,4,0}}}));
        CHECK(!walls.resolve(a));
    } else if (name=="bridge") {
        CHECK(walls.build({fence(1.28,5)}));
        CHECK(!walls.resolve(a) && walls.clear(a.to,2));
        CHECK(walls.build({{{1.28,-10,-6},{1.28,10,6}}}));
        CHECK(!walls.clear(a.to,2) && walls.resolve(a));
    } else if (name=="back") {
        CHECK(walls.build({fence(-7.68)}));
        a=forward(0,-12);
        CHECK(walls.resolve(a) && a.speed==0 && close(a.to.x,-.05));
    } else if (name=="turn") {
        CHECK(walls.build({{{-7,-1.3,0},{-6,-1.3,0}}}));
        a.to.yaw=.02;
        CHECK(walls.resolve(a) && a.to.yaw>0 && a.to.yaw<.02 && a.to.yaw_rate==0);
    } else if (name=="invalid") {
        CHECK(!walls.build({Fence{}}) && !walls.build({fence(1e8)}));
        CHECK(!walls.build({fence(std::numeric_limits<double>::quiet_NaN())}));
        CHECK(!walls.build({{{0,0,0},{1001,0,0}}}) && walls.size()==1);
        a.to.x=1e9;
        CHECK(!walls.resolve(a));
    } else CHECK(false);
}

void pair_test(std::string_view name) {
    auto a=forward(),b=forward(8.91,0);
    if (name=="rear") {
        auto hit=sim::collide(a,b);
        CHECK(hit && close(hit.time,.5) && close(hit.impulse,30000));
        CHECK(close(a.speed,6) && close(b.speed,6) && close(b.to.x-a.to.x,8.86));
    } else if (name=="mass") {
        b.mass=10000;
        CHECK(sim::collide(a,b));
        CHECK(close(a.speed,4) && close(b.speed,4));
        CHECK(close(a.mass*a.speed+b.mass*b.speed,60000));
    } else if (name=="opposite") {
        b=forward(2.56,-12);
        b.from.yaw=b.to.yaw=pi;
        b.speed=12;
        CHECK(sim::collide(a,b) && close(a.speed,0) && close(b.speed,0));
    } else if (name=="clear") {
        b.from.z=b.to.z=5;
        CHECK(!sim::collide(a,b));
        b=forward(8.91,15);
        CHECK(!sim::collide(a,b));
        b=forward(8.91,0);
        b.from.y=b.to.y=2.47;
        CHECK(!sim::collide(a,b));
    } else if (name=="project") {
        // A lane follower returns to the centreline after a previous hit.
        // Its geometrical sweep is much faster than the moving truck.
        b=forward(8.91,8);
        a.to.x=1.;
        CHECK(sim::collide(a,b));
        CHECK(close(a.speed,10) && close(b.speed,10));
    } else if (name=="separate") {
        b=forward(8.91,13);
        a.to.x=1.;
        CHECK(!sim::collide(a,b) && a.speed==12 && b.speed==13);
    } else if (name=="energy") {
        unsigned hits=0;
        for (int i=-20;i<=20;++i) for (int j=-10;j<=10;++j) for (int k=1;k<=5;++k) {
            a=forward(0,12,1000*k);
            b=forward(8.86,j,7500);
            b.from.y=b.to.y=.04*i;
            a.to.x=.8;
            a.to.yaw=i*.012;
            b.to.yaw=-i*.006;
            const auto kinetic=[](const Motion& m) { return .5*m.mass*m.speed*m.speed; };
            const auto before=kinetic(a)+kinetic(b);
            if (sim::collide(a,b)) ++hits;
            CHECK(kinetic(a)+kinetic(b)<=before+1e-7);
        }
        CHECK(hits>1000);
    } else if (name=="car") {
        b=forward(4.73,0,1500);
        b.body=Body::car;
        CHECK(sim::collide(a,b) && close(a.speed,b.speed) && b.speed>9);
    } else CHECK(false);
}

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    return v;
}

Delivery game(double resistance=.75,std::uint64_t opening=1000000,std::uint32_t seed=42) {
    auto v=truck();
    Order o;
    o.from="0101";
    o.to="0200";
    Product item{"ITEM",0,Body::truck,5,.25,100,.8,resistance};
    o.seed=seed;
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,opening,0,0,item};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    return std::get<Delivery>(Delivery::create(o,std::move(r),v));
}

void world_test(std::string_view name) {
    auto g=game();
    sim::Race world;
    auto& goods=*g.order().bill->product;
    const auto& route=g.route();
    const auto& lane=g.cars().front();
    auto driver=forward(116.09);
    std::vector<Fence> walls;
    if (name=="sandwich") walls.push_back(fence(89.83));
    CHECK(world.prepare(route,goods,g.shipment(),walls,{{truck()}},g.cars(),g.deadline()));
    CHECK(!world.step(route,2,&driver));
    if (name=="rival") {
        driver.from.y=driver.to.y=3;
        CHECK(world.step(route,1,&driver) && world.collisions()==1);
        CHECK(world.impacts().front().kind==sim::ContactKind::rival);
        CHECK(world.damage_speed()>2 && driver.speed<12);
        const auto& r=world.drivers().front();
        CHECK(r.integrity<1 && r.drive.speed_m_s>1);
    } else if (name=="traffic") {
        driver=forward(75.27,30);
        driver.from.y=driver.to.y=-1.9;
        CHECK(world.step(route,1,&driver) && world.collisions()==1);
        CHECK(world.impacts().front().kind==sim::ContactKind::traffic);
        CHECK(world.damage_speed()>2 && world.flow()[0].speed>lane.mm_s*.001 && driver.speed<30);
    } else if (name=="sandwich") {
        driver=forward(88.6,0);
        driver.from.y=driver.to.y=-1.9;
        CHECK(world.step(route,1,&driver) && world.collisions()==2);
        CHECK(close(driver.to.x,88.6) && driver.speed==0);
    } else CHECK(false);
    CHECK(!world.step(route,1,&driver));
}

void dispatch_test(std::string_view name) {
    auto g=game();
    const auto& route=g.route();
    const auto& goods=*g.order().bill->product;
    const auto entrants=std::vector<Entrant>(5,Entrant{truck()});
    const auto period=sim::Dispatch::period;
    if (name=="distant" || name=="ahead") {
        sim::Rival r{truck(),g.shipment()};
        r.power_w_kg=39.;
        r.cruise=24.;
        if (name=="distant") {
            CHECK(close(r.target_speed(15,12,400),15));
            CHECK(close(r.target_speed(15,12,550),18));
            CHECK(close(r.target_speed(15,12,700),21));
            CHECK(close(r.target_speed(15,12,5000),21));
            CHECK(close(r.target_speed(28,12,5000),24));
            r.cruise=20.;
            CHECK(close(r.target_speed(15,12,5000),15));
        } else {
            CHECK(close(r.target_speed(28,15,-1600),15));
            CHECK(close(r.target_speed(28,15,-1630),14));
            CHECK(close(r.target_speed(28,15,-3000),10));
            CHECK(close(r.target_speed(6,15,-3000),6));
        }
        return;
    }
    if (name=="pace") {
        CHECK(close(sim::pursuit_speed(22,16,-14),18));
        CHECK(close(sim::pursuit_speed(22,16,0),18));
        CHECK(close(sim::pursuit_speed(22,16,150),19.2));
        CHECK(close(sim::pursuit_speed(22,16,300),22));
        CHECK(close(sim::pursuit_speed(22,14,500),19.6));
        return;
    }
    if (name=="reserve") {
        CHECK(close(sim::pursuit_speed(10,0,100),10));
        CHECK(close(sim::pursuit_speed(23,40,300),21));
        CHECK(close(sim::pursuit_speed(50,40,9999),20));
        CHECK(close(sim::pursuit_speed(18,30,300),18));
        return;
    }
    if (name=="pool") {
        std::vector<VehicleSpec> fleet;
        for (std::uint32_t slot=0;slot<12;++slot) {
            auto v=truck();
            v.slot=slot;
            fleet.push_back(v);
        }
        fleet[1].body=Body::car;
        fleet[2].trailer_type_raw=1;
        fleet[3].max_torque_nm=0;
        fleet[4].capacity.kg=0;
        const auto choose=[&](unsigned seed) {
            return sim::select_rivals(fleet,0,goods,*route.pricing,seed);
        };
        auto slots=choose(42);
        CHECK(slots.size()==5 && slots==choose(42) && slots!=choose(7));
        for (std::size_t i=0;i<slots.size();++i) {
            CHECK(slots[i]>=5 && slots[i]<fleet.size());
            for (std::size_t j=0;j<i;++j) CHECK(slots[j]!=slots[i]);
        }
        fleet.resize(5);
        CHECK(choose(42).empty());
        return;
    }
    if (name=="manual") {
        CHECK(!g.enable_race({},{{truck(),12}},sim::Dispatch{}));
        CHECK(!g.enable_race({},{{truck(),1,Location{350,1,0}}},sim::Dispatch{}));
        CHECK(!g.enable_race({},std::vector<Entrant>(6,Entrant{truck()}),sim::Dispatch{}));
        CHECK(!g.race() && g.enable_race({},entrants,sim::Dispatch{}));
        CHECK(g.race()->field()==1);
        g.step(DepotAction::load);
        CHECK(g.race()->field()==4 && g.place()==4);
        for (const auto& r:g.race()->drivers())
            CHECK(r.initial_m<985 && (r.start==1 || (!r.start && !r.running(5000) && !r.drive.tick)));
        return;
    }
    sim::Race world;
    const auto clock=std::uint64_t{period}*2000000+period-3;
    std::vector<Fence> walls;
    if (name=="occupied") walls.push_back(fence(6));
    CHECK(world.prepare(route,goods,g.shipment(),walls,entrants,{},g.deadline(),sim::Dispatch{clock,42}));
    const auto& drivers=world.drivers();
    auto cab=forward(name=="radius" ? 400. : 400.01,0);
    cab.from.y=cab.to.y=0;
    for (std::uint32_t tick=1;tick<=2;++tick) CHECK(world.step(route,tick,&cab));
    CHECK(world.field()==4 && !drivers[3].start && !drivers[4].start);
    if (name=="paid") {
        for (std::uint32_t tick=3;tick<=period+4;++tick) CHECK(world.step(route,tick,nullptr));
        CHECK(world.field()==4 && !drivers[3].start && !drivers[4].start);
        return;
    }
    CHECK(world.step(route,3,&cab));
    if (name=="radius") {
        CHECK(!drivers[3].start && world.field()==4);
        cab=forward(401,0);
    } else {
        CHECK(world.field()==5 && drivers[3].start==3 && !drivers[4].start);
        CHECK(drivers[3].drive.tick==1 && drivers[3].initial_m==0);
    }
    for (std::uint32_t tick=4;tick<period+3;++tick) CHECK(world.step(route,tick,&cab));
    CHECK(!drivers[4].start);
    CHECK(world.step(route,period+3,&cab));
    if (name=="clock") {
        CHECK(world.field()==6 && drivers[4].start==period+3);
        CHECK(drivers[3].drive.tick==period+1 && drivers[4].drive.tick==1);
    } else if (name=="radius") {
        CHECK(world.field()==5 && drivers[3].start==period+3);
    } else if (name=="occupied") {
        CHECK(world.field()==5 && !drivers[4].start && drivers[3].drive.position_m<6);
    } else CHECK(false);
}

void pass_test(std::string_view name) {
    auto g=game();
    auto weak=truck();
    weak.max_torque_nm*=.45f;
    std::array<TrafficCar,3> flow{};
    std::vector<Fence> walls;
    if (name=="narrow") walls.push_back({{0,-2,0},{1000,-2,0}});
    else if (name=="merge") walls.push_back({{275,-2,0},{1000,-2,0}});
    else if (name=="traffic") flow[0]={190000,1000000,13500};
    else if (name=="equal") weak=truck();
    else CHECK(name=="free" || name=="player" || name=="reverse");
    sim::Race world;
    const auto& route=g.route();
    std::vector<Entrant> grid{{truck(),1,Location{100,0,0}},{weak,1,Location{135,0,0}}};
    const auto swap=name=="reverse";
    if (swap) std::swap(grid[0],grid[1]);
    CHECK(world.prepare(route,*g.order().bill->product,g.shipment(),walls,grid,flow,g.deadline()));
    const auto& front=world.drivers()[swap ? 0u : 1u];
    const auto& back=world.drivers()[swap ? 1u : 0u];
    const bool clear=name=="free" || swap;
    bool alongside=false, shifted=false, returned=false;
    for (std::uint32_t t=1;t<=g.deadline() && !world.complete();++t) {
        const auto old=front.shift_m;
        const auto progress=static_cast<std::uint32_t>((front.drive.position_m+50)*1000);
        auto player=forward(progress*.001,front.drive.speed_m_s);
        player.from.y=player.to.y=-1.9;
        CHECK(world.step(route,t,name=="player" ? &player : nullptr,progress));
        CHECK(std::abs(front.shift_m-old)<=1.5/hz+1e-8);
        if (front.shift_m>0) shifted=true;
        if (shifted && front.shift_m==0) returned=true;
        if (!front.finish && !back.finish && std::abs(front.drive.position_m-back.drive.position_m)<8) {
            CHECK(std::abs(front.cab.y-back.cab.y)>3.25);
            alongside=true;
        }
    }
    CHECK(world.complete() && front.finish && back.finish);
    CHECK(world.collisions()==0 && front.integrity==1 && back.integrity==1);
    CHECK(shifted==clear && alongside==clear && returned==clear);
    CHECK((back.finish<front.finish)==clear);
}

void alongside_test(std::string_view name) {
    auto g=game();
    sim::Race world;
    CHECK(world.prepare(g.route(),*g.order().bill->product,g.shipment(),{},
                        {{truck(),1,Location{100,0,0}}},{},g.deadline()));
    const auto& r=world.drivers().front();
    std::uint32_t t=0;
    while (r.drive.speed_m_s<7 && t<5*hz) CHECK(world.step(g.route(),++t,nullptr));
    CHECK(r.drive.speed_m_s>=7 && !r.passing);
    const auto sample=[&](double gap,double speed_change,double y=-1.) {
        const auto x=r.drive.position_m+gap;
        auto cab=forward(x,r.drive.speed_m_s+speed_change);
        cab.from.y=cab.to.y=y;
        CHECK(world.step(g.route(),++t,&cab,static_cast<std::uint32_t>(x*1000)));
        CHECK(!world.collisions());
        return r.passing;
    };
    if (name=="pace") {
        // A brief speed dip by a faster player is not a passing opportunity.
        while (t<30*hz) {
            auto cab=forward(950.,40.);
            CHECK(world.step(g.route(),++t,&cab,950000));
        }
        CHECK(!r.finish && !r.passing && !sample(22.,-2.));
    } else if (name=="gain") {
        CHECK(!sample(22.,1.01));
        CHECK(sample(22.,1.));
    } else if (name=="clear") {
        CHECK(sample(22.,-2.));
        CHECK(sample(0.,2.));
        CHECK(sample(-11.99,2.));
        CHECK(!sample(-12.01,2.));
    } else if (name=="lateral") {
        CHECK(sample(22.,-2.));
        CHECK(!sample(20.,-2.,0.));
    } else CHECK(false);
}

void convoy_test(std::string_view name) {
    auto g=game();
    auto slow=truck();
    slow.max_torque_nm*=.45f;
    std::array<TrafficCar,3> flow{};
    std::vector<Fence> walls;
    const bool clear=name=="pair" || name=="reverse" || name=="three";
    const bool rear=name=="rear";
    const bool player=name=="player";
    if (name=="divider") walls.push_back({{0,-2,0},{1000,-2,0}});
    else if (name=="short") walls.push_back({{365,-2,0},{1000,-2,0}});
    else if (name=="traffic") flow[0]={210000,1000000,12000};
    else CHECK(clear || rear || player || name=="equal");
    std::vector<Entrant> grid{
        {name=="equal" ? slow : truck(),1,Location{100,0,0}},
        {slow,1,Location{125,0,0}}, {slow,1,Location{150,0,0}}};
    if (name=="three") grid.push_back({slow,1,Location{175,0,0}});
    if (rear) grid.push_back({truck(),1,Location{75,0,0}});
    const bool reverse=name=="reverse";
    if (reverse) std::swap(grid[0],grid[2]);
    sim::Race world;
    CHECK(world.prepare(g.route(),*g.order().bill->product,g.shipment(),walls,grid,flow,g.deadline()));
    const auto& drivers=world.drivers();
    const auto& back=drivers[reverse ? 2 : 0];
    unsigned moved=0,passed=0;
    for (std::uint32_t t=1;t<=g.deadline() && !world.complete();++t) {
        const auto progress=static_cast<std::uint32_t>((back.drive.position_m+90)*1000);
        auto cab=forward(progress*.001,back.drive.speed_m_s);
        cab.from.y=cab.to.y=-1.9;
        CHECK(world.step(g.route(),t,player ? &cab : nullptr,progress));
        world.settle(false,42);
        unsigned shifted=0;
        for (const auto& other:drivers) if (&other!=&back) {
            if (other.shift_m>0) ++shifted;
            if (other.running(t) && back.running(t) &&
                std::abs(other.drive.position_m-back.drive.position_m)<8) {
                CHECK(std::abs(other.cab.y-back.cab.y)>3.25);
                passed|=other.initial_m==125 ? 1u : other.initial_m==150 ? 2u : 4u;
            }
        }
        moved=std::max(moved,shifted);
        if (!clear && !rear) CHECK(!back.group_pass);
        // A fast follower in the rear blind spot vetoes the first request
        // only until its position changes.
        if (rear && t==3*hz) {
            CHECK(!moved && !back.group_pass);
            return;
        }
    }
    CHECK(world.complete() && world.first_delivery() && !world.collisions());
    for (const auto& r:drivers) CHECK(r.finish && r.integrity==1 && r.shift_m==0);
    if (clear) {
        CHECK(moved==drivers.size()-1 && passed==(name=="three" ? 7u : 3u));
        CHECK(world.first_delivery()->driver==(reverse ? 3u : 1u));
        CHECK(world.winner_licences().count()==1 && !back.group_pass);
    } else {
        CHECK(!moved && !passed && back.finish>drivers[1].finish);
    }
}

void follow_test(std::string_view name) {
    auto g=game();
    auto weak=truck(),middle=truck();
    weak.max_torque_nm*=.38f;
    middle.max_torque_nm*=.55f;
    const bool swapped=name=="reverse";
    const bool expected=swapped || name=="free";
    const bool player=name=="player";
    const bool short_lane=name=="short";
    const bool equal=name=="equal";
    const bool traffic=name=="traffic";
    CHECK(expected || player || short_lane || equal || traffic);
    // The first pass has 640 m available. A smaller speed advantage
    // over the last truck requires more space to follow through.
    auto head=truck();
    head.max_torque_nm*=.5f;
    std::vector<Entrant> grid{
        {truck(),1,Location{100,0,0}}, {weak,1,Location{125,0,0}},
        {equal ? head : middle,1,Location{150,0,0}}, {head,1,Location{175,0,0}}};
    if (swapped) std::reverse(grid.begin(),grid.end());
    const unsigned lead=swapped ? 3 : 0, middle_id=swapped ? 1 : 2;
    std::vector<Fence> walls;
    if (short_lane) walls.push_back({{740,-2,0},{960,-2,0}});
    std::array<TrafficCar,3> flow{};
    if (traffic) flow[0]={740000,960000,0};
    sim::Race world;
    CHECK(world.prepare(g.route(),*g.order().bill->product,g.shipment(),walls,grid,flow,g.deadline()));
    const auto& d=world.drivers();
    const auto& first=d[lead];
    const auto& follower=d[middle_id];
    const auto& front=d[swapped ? 0 : 3];
    bool opened=false,joined=false,cleared=false;
    for (std::uint32_t t=1;t<=g.deadline() && !world.complete();++t) {
        const auto old_shift=follower.shift_m;
        const auto old_gap=first.drive.position_m-follower.drive.position_m;
        auto cab=forward(740,0);
        cab.from.y=cab.to.y=-1.9;
        CHECK(world.step(g.route(),t,player ? &cab : nullptr,740000));
        world.settle(false,42);
        CHECK(std::abs(follower.shift_m-old_shift)<=1.5/hz+1e-8);
        if (follower.yield_to==lead+1 && front.yield_to==lead+1) opened=true;
        if (follower.pass_leader) {
            CHECK(expected && opened && first.group_pass && follower.group_pass);
            CHECK(follower.pass_leader==lead+1 && front.yield_to==middle_id+1);
            if (!joined) CHECK(old_gap>=20 && old_shift>3.3);
            joined=true;
        }
        if (joined && !front.yield_to && !front.shift_m) cleared=true;
        if (!front.finish && !follower.finish &&
            std::abs(front.drive.position_m-follower.drive.position_m)<8.)
            CHECK(std::abs(front.cab.y-follower.cab.y)>3.25);
        if (!expected && opened && !follower.yield_to) {
            CHECK(!joined && front.drive.position_m>follower.drive.position_m);
            return;
        }
    }
    CHECK(expected && opened && joined && cleared && world.complete() && !world.collisions());
    CHECK(first.finish && first.finish<follower.finish && follower.finish<front.finish);
    CHECK(world.first_delivery()->driver==lead+1 && !follower.pass_leader);
    for (const auto& r:d) CHECK(r.finish && r.integrity==1 && !r.group_pass && !r.yield_to);
}

void licence_test(std::string_view name) {
    sim::Licences book;
    constexpr auto big=std::uint64_t{1}<<35;
    if (name=="order") {
        CHECK(!book.first() && !book.last() && !book.spend(big));
        CHECK(!book.grant(big,big-1) && !book.grant(big,big));
        CHECK(book.grant(big,big+90) && book.grant(big,big+20) && book.grant(big,big+60));
        CHECK(book.first()==big+20 && book.last()==big+90 && book.count()==3);
        CHECK(book.spend(big+10)==big+20 && book.first()==big+60);
        CHECK(book.spend(big+60)==big+60 && book.spend(big+90)==big+90);
        CHECK(!book.count() && !book.spend(big+90));
    } else if (name=="expiry") {
        CHECK(book.grant(0,20) && book.grant(0,40) && book.grant(0,20));
        CHECK(book.expire(20)==0 && book.count()==3);
        CHECK(book.expire(21)==2 && book.count()==1 && book.first()==40);
        CHECK(book.expire(21)==0 && !book.spend(41) && !book.first());
        CHECK(book.grant(60,70) && book.grant(71,80) && book.count()==1);
    } else if (name=="term") {
        const auto first=sim::delivery_term(42);
        CHECK(first!=sim::delivery_term(43));
        for (std::uint32_t i=0;i<1024;++i) {
            const auto term=sim::delivery_term(i);
            CHECK(term>=360*hz && term<720*hz && !(term%hz));
        }
        CHECK(sim::delivery_term(42)==first);
    } else CHECK(false);
}

void award_test(std::string_view name) {
    auto g=game();
    const auto& s=g.state();
    const auto& world=g.race();
    const auto fee=g.fee();
    if (name=="solo" || name=="future" || name=="player") {
        std::vector<Entrant> grid;
        if (name!="solo")
            grid.push_back({truck(),(name=="future" ? 120u : 45u)*hz,Location{10,0,0}});
        CHECK(g.enable_race({},grid));
        g.step(DepotAction::load);
        while (!g.finished()) g.step();
        CHECK(g.success() && g.place()==1 && g.paid_cents()==fee);
        const auto& win=world->first_delivery();
        CHECK(win && !win->driver && win->tick==s.tick);
        if (name=="player") {
            CHECK(world->field()==2 && win->licence_until>s.tick && world->winner_licences().count()==1);
            CHECK(world->winner_licences().first()==win->licence_until);
        } else CHECK(world->field()==1 && !win->licence_until && !world->winner_licences().count());
        const auto expiry=win->licence_until;
        CHECK(g.finish_race() && g.finish_race());
        CHECK(win->licence_until==expiry && !win->driver && win->tick==s.tick);
        for (const auto& r:world->drivers()) {
            CHECK(r.finish>s.tick && r.transaction_micro==std::llround(r.lot.rate*1e6));
        }
        return;
    }
    if (name=="cancel") {
        CHECK(g.enable_race({},{{truck()}}));
        g.step(DepotAction::load);
        g.step(DepotAction::drop);
        CHECK(g.finished() && !g.success() && !world->first_delivery());
        CHECK(!world->winner_licences().count() && !world->drivers().front().transaction_micro);
        return;
    }
    CHECK(g.enable_race({},{{truck(),1,Location{100,0,0}},{truck(),1,Location{750,0,0}}}));
    const auto& drivers=world->drivers();
    const auto& win=world->first_delivery();
    g.step(DepotAction::load);
    while (!g.finished() && !drivers[1].finish) g.step(DepotAction::none,DriveKey::release);
    CHECK(!g.finished() && win && win->driver==2 && win->tick==s.tick);
    CHECK(!drivers[0].transaction_micro && !g.transaction_micro());
    const auto payment=drivers[1].transaction_micro;
    CHECK(payment==std::llround(drivers[1].lot.rate*1.5e6));
    CHECK(world->winner_licences().count()==1 && world->winner_licences().first()==win->licence_until);
    if (name=="rival") {
        while (!g.finished() && !world->complete()) g.step(DepotAction::none,DriveKey::release);
        CHECK(!g.finished() && g.place()==3 && win->driver==2 && g.ahead());
        CHECK(drivers[0].transaction_micro==std::llround(drivers[0].lot.rate*1e6));
        CHECK(drivers[1].transaction_micro==payment && world->winner_licences().count()==1);
        while (!g.finished()) g.step();
        CHECK(g.success() && g.finish_race() && win->driver==2 && g.paid_cents()<fee);
    } else if (name=="retire") {
        g.step(DepotAction::drop);
        CHECK(g.finished() && !g.success() && win->driver==2);
        CHECK(drivers[1].transaction_micro==payment && !drivers[0].transaction_micro);
    } else CHECK(false);
}

void bargain_test(std::string_view name) {
    using Key=sim::RadioKey;
    using Reply=sim::Reception;
    using Ask=sim::RivalRequest;
    if (name=="price") {
        CHECK(sim::rival_price(6590.540896,true,Ask::yield)==1647635224);
        CHECK(sim::rival_price(6590.540896,true,Ask::dump)==1700000000);
        CHECK(sim::rival_price(6590.540896,false,Ask::yield)==600000000);
        CHECK(!sim::rival_price(6590.540896,false,Ask::dump));
        CHECK(!sim::rival_price(std::numeric_limits<double>::quiet_NaN(),true,Ask::dump));
        CHECK(!sim::rival_price(1e80,true,Ask::yield));
        return;
    }
    if (name=="round") {
        const auto cost=[](double x) { return sim::rival_price(x*4,true,Ask::dump); };
        CHECK(!cost(.99) && cost(19.999)==19000000 && cost(20.999)==20000000);
        CHECK(cost(21)==30000000 && cost(190)==190000000 && cost(199)==200000000);
        CHECK(cost(200.9)==200000000 && cost(201)==300000000 && cost(2001)==2100000000);
        return;
    }
    const auto price=sim::rival_price(game().rate(),true,Ask::dump);
    const auto funds=name=="exact" ? price : name=="short" ? price-1 : 10000000000ll;
    auto g=game(.75,static_cast<std::uint64_t>(funds),name=="refuse" ? 1000 : 42);
    const auto send=[&](Key k) { return g.press_radio(k); };
    const auto& s=g.state();
    const auto& world=g.race();
    const auto& pending=g.pending_offer();
    const bool multiple=name=="others" || name=="change";
    std::vector<Entrant> grid{{truck(),1,Location{35,0,0}}};
    if (multiple) grid.push_back({truck(),1,Location{976,0,0}});
    CHECK(g.enable_race({},grid));
    CHECK(!world->quote(1,Ask::dump));
    g.step(DepotAction::load);
    const auto& r=world->drivers()[0];
    CHECK(s.tick==1 && s.cargo && r.lot.quantity>0);
    CHECK(send(Key::toggle)==Reply::ok);
    if (name=="driver") {
        CHECK(g.radio().selected()->channel==sim::Channel::driver);
        CHECK(send(Key::call)==Reply::ok && send(Key::dump)==Reply::unavailable);
        CHECK(!pending && send(Key::confirm)==Reply::unavailable && !g.radio_spent_micro());
        return;
    }
    if (g.radio().selected()->channel!=sim::Channel::rival) CHECK(send(Key::next)==Reply::ok);
    CHECK(g.radio().selected()->id==2 && send(Key::dump)==Reply::unavailable);
    CHECK(send(Key::call)==Reply::ok);
    if (name=="refuse") {
        CHECK(send(Key::dump)==Reply::refused && send(Key::scan)==Reply::ok);
        CHECK(send(Key::dump)==Reply::refused && send(Key::yield)==Reply::refused);
        CHECK(!pending && send(Key::confirm)==Reply::unavailable && !g.radio_spent_micro());
        CHECK(g.balance_micro()==funds && !r.conceded && !r.retired);
        return;
    }
    if (name=="yield" || name=="pace" || name=="both" || name=="arrive") {
        const auto cargo=r.lot.kg;
        const auto fee=std::llround(g.rate()*250000);
        CHECK(send(Key::yield)==Reply::ok && pending && pending->price_micro==fee);
        CHECK(!r.conceded && !g.radio_spent_micro());
        CHECK(send(Key::confirm)==Reply::ok && !pending && g.radio_spent_micro()==fee);
        CHECK(g.radio().mode()==sim::RadioMode::talking && g.balance_micro()==funds-fee);
        CHECK(!r.transaction_micro && r.lot.kg==cargo && r.conceded==1 && r.running(1));
        CHECK(world->field()==2 && g.place()==2 && !world->complete());
        CHECK(send(Key::yield)==Reply::unavailable && send(Key::confirm)==Reply::unavailable);
        if (name=="pace") {
            CHECK(close(r.target_speed(30,0,-500),50./3.6));
            CHECK(close(r.target_speed(30,18,500),18) && close(r.target_speed(30,25,500),20));
            CHECK(close(r.target_speed(6,18,500),6));
        } else if (name=="both") {
            CHECK(send(Key::dump)==Reply::ok && send(Key::confirm)==Reply::ok);
            CHECK(g.radio_spent_micro()==price+fee && r.discarded && world->complete());
        } else if (name=="arrive") {
            while (!g.finished() && !world->complete()) g.step(DepotAction::none,DriveKey::release);
            CHECK(r.finish && !r.retired && g.ahead() && g.place()==2);
            CHECK(r.transaction_micro==std::llround(r.lot.rate*1.5e6));
            CHECK(world->first_delivery()->driver==1 && world->winner_licences().count()==1);
        }
        return;
    }
    const auto cargo=r.lot;
    const auto at=r.cab;
    CHECK(send(Key::dump)==Reply::ok && pending && pending->driver==1 && pending->price_micro==price);
    CHECK(send(Key::yield)==Reply::unavailable && pending->request==Ask::dump);
    CHECK(!g.radio_spent_micro() && g.balance_micro()==funds && !r.retired);
    if (name=="cancel" || name=="close") {
        CHECK(send(name=="cancel" ? Key::back : Key::toggle)==Reply::ok && !pending);
        CHECK(g.radio().mode()==(name=="cancel" ? sim::RadioMode::talking : sim::RadioMode::off));
        CHECK(send(Key::confirm)==Reply::unavailable && !r.retired && g.balance_micro()==funds);
        return;
    }
    if (name=="range" || name=="change" || name=="end") {
        if (name=="end") g.step(DepotAction::drop);
        else while (pending && !g.finished()) g.step(DepotAction::none,DriveKey::release);
        CHECK(!pending && !r.retired && !g.radio_spent_micro());
        if (name=="range") CHECK(send(Key::confirm)==Reply::lost && !g.finished());
        else CHECK(send(Key::confirm)==Reply::unavailable);
        if (name=="change") {
            CHECK(g.ahead() && send(Key::dump)==Reply::unavailable);
            CHECK(send(Key::yield)==Reply::ok && pending->price_micro==600000000);
        }
        return;
    }
    if (name=="short") {
        CHECK(send(Key::confirm)==Reply::funds && !pending && !r.retired);
        CHECK(send(Key::confirm)==Reply::unavailable && g.balance_micro()==price-1);
        return;
    }
    CHECK(send(Key::confirm)==Reply::ok && !pending && r.retired==1 && r.discarded);
    CHECK(r.discarded->quantity==cargo.quantity && !r.lot.quantity && r.integrity==1);
    CHECK(r.transaction_micro==-std::llround(cargo.full_value*1e6));
    CHECK(g.radio().mode()==sim::RadioMode::off && send(Key::confirm)==Reply::unavailable);
    CHECK(g.radio_spent_micro()==price && g.balance_micro()==funds-price && !g.transaction_micro());
    CHECK(s.balance==(funds-price+5000)/10000 && !r.finish && !world->quote(1,Ask::dump));
    if (name=="exact") CHECK(!s.balance && !g.balance_micro());
    else if (name=="others") {
        CHECK(g.place()==2 && world->field()==2 && !world->complete());
        CHECK(world->drivers()[1].running(s.tick) && world->quote(2,Ask::dump));
    } else if (name=="settle") {
        const auto fee=g.fee();
        while (!g.finished()) g.step();
        CHECK(g.success() && g.finish_race() && g.place()==1 && g.paid_cents()==fee);
        CHECK(g.balance_micro()==funds-price+g.transaction_micro() && !r.finish);
        CHECK(!world->winner_licences().count() && !world->first_delivery()->driver);
        CHECK(r.cab.x==at.x && r.cab.y==at.y && r.cab.z==at.z);
    } else if (name=="forfeit") {
        g.step(DepotAction::drop);
        CHECK(g.finished() && !g.success() && g.transaction_micro()==-std::llround(g.shipment().full_value*1e6));
        CHECK(g.balance_micro()==funds-price+g.transaction_micro());
    } else CHECK(name=="last" && g.place()==1 && world->field()==1 && world->complete());
}

void session_test(std::string_view name) {
    auto g=game();
    const auto& s=g.state();
    const auto price=g.fee();
    Entrant entry{truck()};
    const auto idle=[&] { g.step(DepotAction::none,DriveKey::release); };
    if (name=="reject") {
        CHECK(!g.enable_race({Fence{}},{}));
        CHECK(!g.enable_race({},std::vector<Entrant>(13,entry)));
        auto car=truck();
        car.body=Body::car;
        CHECK(!g.enable_race({},{{car}}));
        CHECK(!g.enable_race({},{{truck(),0}}));
        CHECK(!g.enable_race({},{{truck(),g.deadline()}}));
        CHECK(!g.enable_race({},{{truck(),1,Location{350,15,0}}}));
        CHECK(!g.enable_race({},{{truck(),1,Location{996,0,0}}}));
        CHECK(!g.enable_race({},{{truck(),1,Location{100,0,0}},{truck(),1,Location{103,0,0}}}));
        CHECK(!g.race() && g.enable_race({},{}));
        CHECK(!g.enable_race({},{}));
    } else if (name=="wall" || name=="touch") {
        const auto x=name=="wall" ? 65. : 1.24;
        CHECK(g.enable_race({fence(x)},{}));
        g.step(DepotAction::load);
        while (!g.finished() && !g.race()->collisions()) g.step(DepotAction::none,DriveKey::kickdown);
        CHECK(!g.finished() && g.race()->collisions()==1 && close(s.cab.x,x-1.23));
        const auto& hit=g.race()->impacts().front();
        CHECK(hit.kind==sim::ContactKind::fence && hit.tick==s.tick && s.drive.speed_m_s==0);
        CHECK(close(hit.delta_v,hit.contact.impulse/(static_cast<double>(truck().mass_kg)+s.cargo)));
        if (name=="wall") {
            CHECK(g.integrity()<1 && close(g.integrity(),1-.005*hit.delta_v));
            CHECK(g.fee()<price && g.charge()>0 && !g.transaction_micro());
        } else CHECK(g.integrity()==1 && price==g.fee());
        const auto intact=g.integrity();
        for (int i=0;i<500;++i) g.step(DepotAction::none,DriveKey::up);
        CHECK(close(s.cab.x,x-1.23) && close(g.integrity(),intact) && !s.received);
        CHECK(g.race()->collisions()==1 && !g.impact(10) && !g.rival_arrived());
    } else if (name=="fragile") {
        auto soft=game(.5);
        for (auto* run:{&g,&soft}) {
            CHECK(run->enable_race({fence(45)},{}));
            run->step(DepotAction::load);
            while (!run->finished() && !run->race()->collisions()) run->step();
            CHECK(run->race()->collisions()==1 && run->integrity()<1);
        }
        CHECK(soft.state().tick==s.tick && close(1-soft.integrity(),2*(1-g.integrity())));
        CHECK(soft.fee()<g.fee());
    } else if (name=="settle") {
        CHECK(g.enable_race({{{66,1.10,0},{66,10,0}}},{}));
        g.step(DepotAction::load);
        while (!g.finished()) g.step();
        CHECK(g.success() && g.race()->collisions() && g.charge()>0 && g.paid_cents()<price);
        CHECK(g.transaction_micro()==std::llround((g.shipment().rate*1.5-g.charge())*1e6));
    } else if (name=="pending") {
        entry.start=241;
        entry.point=Location{407,1,0};
        CHECK(g.enable_race({}, {entry}));
        const auto& r=g.race()->drivers().front();
        CHECK(close(r.initial_m,407) && !g.finish_race());
        g.step(DepotAction::load);
        while (s.tick<240) idle();
        CHECK(!r.drive.tick && g.place()==1);
        while (s.tick<500) idle();
        CHECK(r.drive.tick==260 && r.drive.position_m>407 && r.drive.speed_m_s>0);
        CHECK(g.place()==2 && !g.ahead() && g.fee()==price && g.progress()==0);
    } else if (name=="mass") {
        CHECK(g.enable_race({}, {entry}));
        const auto& r=g.race()->drivers().front();
        CHECK(r.vehicle.mass_kg==truck().mass_kg+200 && r.lot.quantity==40);
        g.step(DepotAction::load);
        CHECK(s.cargo==170 && g.shipment().quantity==34);
    } else if (name=="finish" || name=="divider") {
        std::vector<Fence> walls;
        if (name=="divider") walls.push_back({{270,2,0},{450,2,0}});
        CHECK(g.enable_race(walls,{entry}));
        g.step(DepotAction::load);
        const auto& r=g.race()->drivers().front();
        while (!g.finished() && !r.finish) idle();
        CHECK(!g.finished() && g.ahead() && r.finish==s.tick && g.place()==2);
        CHECK(sim::inside(*g.route().receiver,r.cab) && !r.retired && r.integrity==1);
        CHECK(g.race()->finishers(s.tick)==0 && g.race()->finishers(s.tick+1)==1);
        CHECK(g.race()->place(s.tick,g.progress(),true)==1);
        CHECK(g.fee()<price && !g.transaction_micro());
        const auto pos=r.drive.position_m;
        while (!g.finished()) g.step();
        CHECK(g.success() && g.finish_race() && g.place()==2 && pos==r.drive.position_m);
        CHECK(g.paid_cents()==g.fee() && g.transaction_micro()==std::llround(g.shipment().rate*1e6));
    } else if (name=="blocked") {
        CHECK(g.enable_race({fence(500)},{entry}));
        g.step(DepotAction::load);
        const auto& r=g.race()->drivers().front();
        while (s.tick<g.deadline()) idle();
        CHECK(!r.finish && r.retired==g.deadline() && !g.ahead() && g.place()==1);
        CHECK(r.cab.x<500 && r.drive.position_m<500 && r.integrity<1);
        idle();
        CHECK(!g.success() && !g.finish_race() && g.events().back().name=="expired");
    } else if (name=="late") {
        entry.start=120*hz;
        CHECK(g.enable_race({}, {entry}));
        g.step(DepotAction::load);
        while (!g.finished()) g.step();
        CHECK(g.success() && s.tick<entry.start && g.place()==1);
        const auto paid=g.transaction_micro();
        const auto tick=s.tick;
        CHECK(g.finish_race() && g.finish_race() && g.race()->drivers()[0].finish>tick);
        CHECK(s.tick==tick && g.place()==1 && !g.ahead() && g.paid_cents()==price);
        CHECK(paid==g.transaction_micro() && g.success());
    } else if (name=="cancel") {
        CHECK(g.enable_race({}, {entry}));
        g.step(DepotAction::load);
        idle();
        const auto t=g.race()->tick();
        g.step(DepotAction::drop);
        idle();
        CHECK(!g.finish_race() && g.race()->tick()==t && g.finished() && !g.success());
        CHECK(g.events().back().name=="forfeited");
    } else if (name=="queue") {
        auto weak=truck();
        weak.max_torque_nm*=.45f;
        // A divider keeps this a single lane. pass.free checks the open road.
        CHECK(g.enable_race({{{50,-1,0},{960,-1,0}}},
                            {{truck(),1,Location{100,0,0}},{weak,1,Location{135,0,0}}}));
        g.step(DepotAction::load);
        const auto& d=g.race()->drivers();
        while (!g.finished() && !g.race()->complete()) {
            if (!d[1].finish) CHECK(d[0].drive.position_m+8<d[1].drive.position_m);
            idle();
        }
        CHECK(d[0].finish>d[1].finish && d[1].finish>0 && g.place()==3);
        CHECK(g.events().size()==4 && g.events().back().name=="rival_arrived");
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view arg) {
    if (arg.substr(0,5)=="wall.") wall_test(arg.substr(5));
    else if (arg.substr(0,5)=="pair.") pair_test(arg.substr(5));
    else if (arg.substr(0,6)=="world.") world_test(arg.substr(6));
    else if (arg.substr(0,9)=="dispatch.") dispatch_test(arg.substr(9));
    else if (arg.substr(0,8)=="licence.") licence_test(arg.substr(8));
    else if (arg.substr(0,6)=="award.") award_test(arg.substr(6));
    else if (arg.substr(0,10)=="alongside.") alongside_test(arg.substr(10));
    else if (arg.substr(0,7)=="follow.") follow_test(arg.substr(7));
    else if (arg.substr(0,7)=="convoy.") convoy_test(arg.substr(7));
    else if (arg.substr(0,5)=="pass.") pass_test(arg.substr(5));
    else if (arg.substr(0,3)=="cb.") bargain_test(arg.substr(3));
    else session_test(arg);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
