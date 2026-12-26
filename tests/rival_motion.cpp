#include "atomic.hpp"
#include "check.hpp"
#include <reht2/session/delivery.hpp>
#include <reht2/sim/delivery.hpp>
#include <reht2/sim/race.hpp>
#include <reht2/sim/steering.hpp>

#include <cmath>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using sim::RivalMotion;
using Mode=RivalMotion::Mode;
constexpr double pi=3.14159265358979323846;

VehicleSpec truck() {
    auto v=session::synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    return v;
}

session::Delivery drive() {
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,40000000000ull,0,0,Product{"ITEM",0,Body::truck,5,.25,100,.8,.75}};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    return std::get<session::Delivery>(session::Delivery::create(o,std::move(r),truck()));
}

void transitions(std::string_view name) {
    RivalMotion a,b;
    a.observe(80.001,1);
    CHECK(!a.local());
    a.observe(80.,2);
    b.observe(100.,1);
    if (name=="range") {
        CHECK(a.local() && !b.local());
        a.observe(249.999,3);
        CHECK(a.local() && a.last_change==2 && a.ticks==2);
        a.observe(250.,4);
        CHECK(!a.local() && a.entries==1 && a.exits==1 && a.last_change==4);
        return;
    }
    if (name=="hold") {
        for (unsigned i=3;i<5000;++i) {
            a.observe(110.,i);
            b.observe(110.,i);
            CHECK(a.local() && !b.local());
        }
        CHECK(a.entries==1 && a.ticks==4998 && !b.ticks);
        return;
    }
    a.observe(300.,3);
    CHECK(a.mode==Mode::aligning);
    TruckPose cab{10,2,0,-pi+.01,.05,.12};
    TruckPose lane{10,0,0,pi-.01};
    if (name=="stopped") {
        const auto held=a.align(cab,lane,lane,0.);
        CHECK(held.x==cab.x && held.y==cab.y && held.yaw==cab.yaw && a.mode==Mode::aligning);
        return;
    }
    for (unsigned i=0;i<200;++i) {
        auto after=lane;
        after.x-=.1;
        auto next=a.align(cab,lane,after,.1);
        CHECK(std::abs(next.x-after.x)<1e-8 && next.y<cab.y && cab.y-next.y<=.015001);
        CHECK(std::abs(std::remainder(next.yaw-cab.yaw,2*pi))<.001);
        CHECK(std::abs(next.wheel)<std::abs(cab.wheel));
        cab=next;
        lane=after;
        if (name=="resume") {
            a.observe(60.,4);
            CHECK(a.local() && a.exits==1 && a.entries==2 && a.ticks==2);
            return;
        }
        if (a.mode==Mode::distant) {
            CHECK(name=="wrap" && !cab.y && !cab.wheel && !cab.yaw_rate && cab.yaw==lane.yaw);
            return;
        }
    }
    CHECK(false);
}

void bicycle(std::string_view name) {
    TruckPose cab{};
    for (unsigned i=0;i<60;++i) {
        const auto before=cab;
        const double ds=name=="stationary" ? 0. : .1;
        const auto sign=name=="right" ? -1. : 1.;
        CHECK(RivalMotion::drive(cab,{10,sign*10,0},ds));
        auto control=before;
        const auto key=sign>0 ? Turn::left : Turn::right;
        CHECK(sim::steer(control,key,ds));
        CHECK(control.x==cab.x && control.y==cab.y && control.yaw==cab.yaw);
    }
    if (name=="stationary") CHECK(cab.wheel>0 && !cab.x && !cab.y && !cab.yaw);
    else if (name=="left") CHECK(cab.x>0 && cab.y>.2 && cab.yaw>0. && cab.wheel>0.);
    else CHECK(name=="right" && cab.x>0 && cab.y<-.2 && cab.yaw<0. && cab.wheel<0.);
}

void curve(Itinerary& r) {
    // A wide quarter-circle with a long exit. The player can drive alongside
    // but is not on the tangent ray in front of the approaching rival.
    r.marks.clear();
    for (unsigned i=0;i<=60;++i) {
        const auto phi=pi*i/120.;
        r.marks.push_back({{120*std::sin(phi),120*(1-std::cos(phi)),0},
                           static_cast<std::uint32_t>(std::llround(phi*120000))});
    }
    r.marks.push_back({{120,900,0},r.length()+780000});
    r.legs[0].end_mm=r.length();
    r.receiver=ReceivingArea{{120,900,0},0,1,7.5,2,2,200};
}

void visits(std::string_view name) {
    auto g=drive();
    const auto& road=g.route();
    sim::Race world;
    CHECK(world.prepare(road,*g.order().bill->product,g.shipment(),{},
                        {{truck(),1,road.marks.front().xyz}},{},g.deadline()));
    const auto& r=world.drivers()[0];
    sim::Motion player;
    player.mass=5000;
    std::uint64_t local=0,all=0;
    for (unsigned tick=1;tick<=1000;++tick) {
        const auto before=r.drive;
        player.from=player.to=r.cab;
        player.from.z=player.to.z=40.;
        const bool present=name=="cycling" ? tick%2==1 : (tick>250 && tick<=500) || tick>750;
        CHECK(world.step(road,tick,present ? &player : nullptr,
                         static_cast<std::uint32_t>(before.position_m*1000)));
        CHECK(r.motion.local()==present && r.drive.tick==tick);
        if (name=="odometer") {
            // On the straight the wheel arc is the integrated speed.
            // Road position is independently rounded to millimetres.
            const auto travel=static_cast<std::uint64_t>(std::llround(
                (r.drive.speed_m_s+before.speed_m_s)*.5e6/hz));
            all+=travel;
            if (present) local+=travel;
            CHECK((all>r.motion.total_um ? all-r.motion.total_um : r.motion.total_um-all)<=tick);
            CHECK((local>r.motion.local_um ? local-r.motion.local_um : r.motion.local_um-local)<=tick);
        }
    }
    const auto& log=world.switches();
    if (name=="departure") {
        CHECK(log.size()==3 && log[0].local && log[0].tick==251 && log[0].driver==1);
        CHECK(!log[1].local && log[1].tick==501 && log[1].range<0.);
        CHECK(log[2].local && log[2].tick==751 && log[2].range>0.);
    } else if (name=="cycling") {
        CHECK(log.size()==256 && log.back().tick==256 && r.motion.last_change==1000);
        CHECK(r.motion.entries==500 && r.motion.exits==500 && r.motion.ticks==500);
    } else CHECK(r.motion.local_um>0 && r.motion.total_um>r.motion.local_um);
}

void race(std::string_view name) {
    auto g=drive();
    auto road=g.route();
    const bool bend=name=="curve" || name=="fast" || name=="slow" || name=="handoff";
    if (bend) curve(road);
    if (name=="slope") {
        road.marks.back()={{800,0,600},1000000};
        road.receiver->centre=road.marks.back().xyz;
    }
    sim::Race world;
    const auto& goods=*g.order().bill->product;
    std::vector<Fence> walls;
    if (name=="wall") walls.push_back({{160,-10,0},{160,10,0}});
    CHECK(world.prepare(road,goods,g.shipment(),walls,{{truck(),3,road.marks.front().xyz}},{},g.deadline()));
    const auto& r=world.drivers()[0];
    const auto load=r.lot.kg;
    bool turned=false,aligned=false,departed=false;
    for (unsigned tick=1;tick<=g.deadline() && !world.complete();++tick) {
        auto before=r.cab;
        const auto previous=r.drive;
        const auto metres=r.drive.position_m;
        // An observer off the road and well behind the cab.
        sim::Motion player;
        player.mass=5000;
        player.from=player.to=before;
        player.from.z+=50.;
        player.to.z+=50.;
        auto mm=static_cast<std::uint32_t>(std::llround(metres*1000));
        if (name=="height") {
            player.from.z=player.to.z=81.;
        } else if (name=="handoff" && metres>=80.) {
            player.from.z=player.to.z=300.;
        } else if (name=="fast" || name=="slow") {
            if (metres<80.) {
                CHECK(world.step(road,tick,nullptr));
                continue;
            }
            mm+=40000;
            const auto theta=mm/120000.;
            player.from=player.to={122.*std::sin(theta),120.-122.*std::cos(theta),0,theta};
            player.speed=previous.speed_m_s-(name=="fast" ? 12. : 1.);
            CHECK(world.step(road,tick,&player,mm) && r.motion.local());
            CHECK(r.passing==(name=="fast"));
            return;
        }
        CHECK(world.step(road,tick,&player,mm));
        world.settle(false,42);
        if (tick<3) {
            CHECK(!r.motion.entries && !r.motion.ticks && r.drive.tick==0);
            continue;
        }
        CHECK(r.drive.tick==previous.tick+1 && r.lot.kg==load);
        CHECK(std::hypot(r.cab.x-before.x,r.cab.y-before.y,r.cab.z-before.z)<.4);
        if (name=="height") {
            CHECK(!r.motion.local() && !r.motion.entries);
            if (tick==hz) return;
            continue;
        }
        if (name=="wall") {
            if (tick>30*hz) {
                CHECK(r.cab.x<160 && r.drive.position_m<160 && !r.drive.speed_m_s);
                CHECK(r.motion.local_um==r.motion.total_um && r.motion.local_um<160000000);
                CHECK(r.last_hit && r.integrity<1 && !r.transaction_micro && !r.finish);
                return;
            }
            continue;
        }
        if (name=="handoff" && metres>=80.) {
            CHECK(!r.motion.local() && r.motion.exits==1);
            if (!departed) {
                CHECK(turned && r.motion.last_change==tick && r.drive.gear==previous.gear);
                CHECK(std::abs(r.drive.speed_m_s-previous.speed_m_s)<.1);
                CHECK(std::abs(before.yaw-r.cab.yaw)<.02);
                departed=true;
            }
            if (r.motion.mode==Mode::distant) aligned=true;
        } else CHECK(r.motion.local() && r.motion.ticks==tick-2);
        if (r.cab.yaw>.2 && r.cab.wheel>0 && r.cab.yaw_rate>.01) turned=true;
        if (name=="slope") {
            const auto ds=(previous.speed_m_s+r.drive.speed_m_s)*.5/hz;
            // Project the cab about the middle heading to remove the
            // lateral sweep of its lever while entering the receiving bay.
            const auto mid=.5*(before.yaw+r.cab.yaw);
            const auto horizontal=(r.cab.x-before.x)*std::cos(mid)+(r.cab.y-before.y)*std::sin(mid);
            CHECK(std::abs(horizontal-ds*.8)<.00001);
            CHECK(std::abs(r.cab.z-.75*r.cab.x)<.001);
        }
        if (r.finish) {
            CHECK(r.motion.entries==1 && !r.retired && r.integrity==1 && r.transaction_micro>0);
            CHECK(sim::crosses(*road.receiver,before,r.cab));
            CHECK(world.first_delivery()->driver==1 && world.first_delivery()->tick==r.finish);
            if (name=="handoff") CHECK(departed && aligned);
            else if (name=="curve") CHECK(turned && !departed);
            else CHECK(name=="slope" || name=="straight");
            return;
        }
        CHECK(!r.transaction_micro);
    }
    CHECK(false);
}
} // namespace

static bool run_case(std::string_view name) {
    if (name.substr(0,5)=="mode.") transitions(name.substr(5));
    else if (name.substr(0,5)=="turn.") bicycle(name.substr(5));
    else if (name=="departure" || name=="cycling" || name=="odometer") visits(name);
    else race(name);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
