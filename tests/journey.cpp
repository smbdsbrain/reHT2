#include "atomic.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/roam.hpp>
#include <reht2/sim/depot.hpp>
#include <filesystem>
#include <iostream>
#include "check.hpp"
#include <reht2/session/player.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/presentation/truck.hpp>

#include <cmath>
#include <algorithm>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace presentation;
using Name=std::string_view;
using Action=DepotAction;
constexpr TripInput gas{{Selector::drive,1000,0}};
constexpr TripInput stop{{Selector::drive,0,1000}};
constexpr auto nan_value=std::numeric_limits<double>::quiet_NaN();

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    v.tank_l=255;
    v.full_load_s=800;
    return v;
}

Itinerary plan() {
    Itinerary r;
    r.from="0101";
    r.to="0200";
    r.marks={{{0,0,0},0},{{50,0,0},50000},{{205,0,0},205000}};
    r.legs={{"first",50000,false},{"last",205000,false}};
    r.pricing=FreightDistances{205,2500};
    r.receiver=ReceivingArea{{205,0,0},1,0,7.5,2,2,200};
    return r;
}

bool path(Name n) {
    auto r=plan();
    if (n=="lane_right" || n=="lane_reverse" || n=="lane_width" || n=="lane_join" ||
        n=="lane_centre" || n=="lane_ramp" || n=="lane_end" || n=="lane_single") {
        for (auto& m:r.marks) {
            m.flags=n=="lane_single" ? 1u : n=="lane_reverse" ? 5u : 9u;
            m.width_m=n=="lane_width" ? 40 : 20;
            if (n=="lane_reverse") m.xyz[0]*=-1;
        }
        if (n=="lane_join") r.marks.insert(r.marks.begin()+2,{{52,0,0},52000});
        const auto t=freight_trail(r,n!="lane_centre").value();
        const auto& line=t.path;
        if (n=="lane_right") CHECK(line[40].y==-5 && t.start.yaw==0);
        if (n=="lane_reverse") CHECK(line[40].y==5);
        if (n=="lane_width") CHECK(line[40].y==-6);
        if (n=="lane_join") CHECK(line[26].y==-5);
        if (n=="lane_centre" || n=="lane_single") CHECK(line[40].y==0);
        if (n=="lane_ramp") for (std::size_t i=1;i<line.size();++i)
            CHECK(std::abs(line[i].y-line[i-1].y)<.281);
        if (n=="lane_end") CHECK(!line.front().y && !line.back().y && line.back().x==205);
        return true;
    }
    if (n=="start_zero" || n=="last_point" || n=="spacing" || n=="rooms" || n=="length" ||
        n=="north" || n=="altitude" || n=="bend") {
        if (n=="north" || n=="bend") r.marks[1].xyz={0,50,0};
        if (n=="altitude") r.marks[0].xyz[2]=13;
        const auto line=freight_trail(r);
        CHECK(line);
        const auto& t=*line;
        if (n=="start_zero") CHECK(t.start.x==0 && t.start.y==0 && t.start.yaw==0);
        if (n=="last_point") CHECK(t.path.back().x==205 && t.path.size()==104);
        if (n=="spacing") CHECK(t.path[1].x==2 && t.path[102].x==204);
        if (n=="rooms") CHECK(t.from=="first" && t.to=="last");
        if (n=="length") CHECK(t.length==205);
        if (n=="north") CHECK(std::abs(t.start.yaw-1.570796327)<.00001);
        if (n=="altitude") CHECK(t.start.ground==13 && t.path.front().z==13);
        if (n=="bend") CHECK(t.path.at(25).y==50 && t.path.at(25).x==0);
        return true;
    }
    if (n=="no_dock") r.receiver.reset();
    else if (n=="no_leg") r.legs.clear();
    else if (n=="no_mark") r.marks.clear();
    else if (n=="no_room") r.legs.front().room.clear();
    else if (n=="open_leg") r.legs.back().end_mm--;
    else if (n=="overlap") r.legs.front().end_mm=r.length();
    else if (n=="invalid_mark") r.marks[1].mm=0;
    else if (n=="bad_origin") r.marks.front().mm=1000;
    else if (n=="oversize") r.legs.back().end_mm=r.marks.back().mm=100000001;
    else if (n=="short") r.legs.back().end_mm=r.marks.back().mm=99999;
    else if (n=="nan_point") r.marks[1].xyz[2]=nan_value;
    else return false;
    CHECK(!freight_trail(r));
    return true;
}

Delivery order(bool competition=false,bool grid=true,double fuel=1,bool upper=false) {
    auto v=truck();
    Order o;
    o.from="0101";
    o.to="0200";
    Product item{"ITEM",0,Body::truck,5.,.25,100,.8,.75};
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,40000000000ull,0,0,item};
    auto route=plan();
    if (upper) route.marks.back().xyz[2]=route.receiver->centre[2]=4;
    auto result=Delivery::create(o,route,v);
    CHECK(std::holds_alternative<Delivery>(result));
    auto d=std::get<Delivery>(std::move(result));
    std::vector<sim::Entrant> drivers;
    if (competition) drivers.push_back({v,1,Location{125,0,0}});
    if (grid) CHECK(d.enable_race({},drivers));
    if (grid) CHECK(d.enable_fuel(fuel));
    return d;
}

Trip start(Name n={}) {
    auto v=truck();
    auto p=freight_trail(plan())->start;
    if (n=="wrong_x") p.x=.25;
    if (n=="wrong_y") p.y=.25;
    if (n=="wrong_yaw") p.yaw=.1;
    if (n=="wrong_z") p.ground=3;
    if (n=="wrong_slot") ++v.slot;
    if (n=="wrong_mass") v.mass_kg+=1;
    if (n=="rolling") p.speed_mm_s=500;
    RoadCell first;
    first.id=1; first.name=n=="wrong_room" ? "other" : "first";
    first.levels={p.ground};
    first.level_material={1};
    auto other=first;
    other.name="last";
    other.id=2;
    first.exits.push_back({"last",{50,20,-1},{50,-20,4},2});
    if (n=="crash") other.walls.push_back({{{120,-15,0},{120,15,0}}});
    auto window=std::make_shared<RoadWindow>();
    window->cells={first,other};
    Passage road;
    road.world=window;
    auto t=Trip::create(v,road,p);
    CHECK(t);
    return std::move(*t);
}

unsigned count(const Delivery& d,Name e) {
    return static_cast<unsigned>(std::count_if(d.events().begin(),d.events().end(),[&](auto& a){return a.name==e;}));
}
struct Game {
    Delivery d;
    Trip t;
    explicit Game(Name n={}) : d(order(n=="race",n!="no_grid",n=="empty" ? 0. : 1.,n=="other_level")),t(start(n)) {}
    void tick(TripInput keys=gas,Action a=Action::none,double wet=0) {
        CHECK(d.step_world(t,keys,a,wet));
        CHECK(t.state().drive.tick==d.state().tick && d.state().tick==d.state().drive.tick);
        CHECK(d.state().drive.speed_m_s==t.state().drive.speed_m_s && t.state().x==d.state().cab.x &&
              t.state().y==d.state().cab.y && t.state().yaw==d.state().cab.yaw);
    }
    void drive(unsigned ticks,TripInput keys=gas,double wet=0) {
        while (ticks-- && !d.finished()) tick(keys,Action::none,wet);
    }
    void load() { tick(gas,Action::load); }
};

bool reject(Name n) {
    Game g(n);
    auto keys=gas;
    auto a=Action::load;
    double wet=0;
    if (n=="wet_nan") wet=nan_value;
    else if (n=="wet_low") wet=-.01;
    else if (n=="wet_high") wet=1.01;
    else if (n=="bad_gas") keys.pedals.throttle=1001;
    else if (n=="bad_brake") keys.pedals.brake=1001;
    else if (n=="bad_selector") keys.pedals.selector=static_cast<Selector>(4);
    else if (n=="hard_left") keys.steer=1001;
    else if (n=="hard_right") keys.steer=-1001;
    else if (n=="hitch") a=Action::hitch;
    else if (n=="gear_action") a=Action::reverse;
    else if (n=="out_of_sync") CHECK(g.t.step(gas)==Step::advanced);
    else if (!(n=="wrong_x" || n=="wrong_y" || n=="wrong_z" || n=="wrong_yaw" || n=="wrong_slot" ||
               n=="wrong_mass" || n=="wrong_room" || n=="rolling" || n=="no_grid")) return false;
    CHECK(!g.d.step_world(g.t,keys,a,wet));
    CHECK(g.d.state().tick==0 && !g.d.state().cargo && g.d.state().phase==Phase::offered);
    return true;
}

bool driving(Name n) {
    Game g(n);
    auto& d=g.d;
    auto& s=d.state();
    auto& t=g.t.state();
    auto& v=*d.vehicle_use();
    if (n=="idle" || n=="early_drop") {
        g.tick(gas,n=="idle" ? Action::none : Action::drop);
        CHECK(!s.tick && !t.drive.tick && d.events().size()==1 && !d.race()->tick());
        return true;
    }
    g.load();
    if (n=="accept") CHECK(s.phase==Phase::driving && s.tick==1 && t.drive.tick==1);
    else if (n=="loaded_mass") CHECK(s.cargo && d.loaded().mass_kg==truck().mass_kg+float(s.cargo));
    else if (n=="prevent_jump") CHECK(t.drive.speed_m_s==0 && !t.x && !v.used_l());
    else if (n=="duplicate_load") {
        g.tick(gas,Action::load);
        CHECK(s.tick==2 && count(d,"accepted")==1 && count(d,"loaded")==1 && s.cargo==d.order().kilograms);
    } else if (n=="one_integrator") {
        d.step(Action::drop);
        CHECK(s.tick==1 && s.cargo && !d.finished());
    } else if (n=="empty") {
        g.drive(500);
        CHECK(!t.drive.speed_m_s && !s.drive.rpm && t.x==0 && !v.used_l() && d.race()->tick()==501);
    } else if (n=="cancel" || n=="loss" || n=="freeze" || n=="no_drift") {
        g.drive(50);
        auto x=t.x,used=v.used_l();
        g.tick(gas,Action::drop);
        if (n=="cancel") CHECK(s.phase==Phase::failed && count(d,"forfeited")==1 && !s.received);
        if (n=="loss") CHECK(d.transaction_micro()<0 && d.balance_micro()==d.opening_micro()+d.transaction_micro());
        if (n=="freeze") CHECK(!d.step_world(g.t,gas) && t.drive.tick==52 && count(d,"forfeited")==1);
        if (n=="no_drift") CHECK(t.x==x && v.used_l()==used);
    } else if (n=="horn") {
        g.tick({gas.pedals,0,true});
        CHECK(t.horn && (t.events&honked));
        g.tick(); CHECK(!t.horn);
    } else if (n=="left" || n=="right" || n=="straight" || n=="off_line") {
        const int angle=n=="left" ? 600 : n=="straight" ? 0 : -600;
        g.drive(480,{gas.pedals,angle});
        if (n=="left") CHECK(t.y>0 && s.cab.yaw>0 && s.cab.wheel>0);
        if (n=="right") CHECK(t.y<0 && s.cab.yaw<0 && s.cab.wheel<0);
        if (n=="straight") CHECK(!t.y && !s.cab.yaw && t.x>0);
        if (n=="off_line") CHECK(std::abs(s.road.offset)>1 && !d.finished());
    } else if (n=="reverse") {
        g.drive(400,{{Selector::reverse,1000,0}});
        CHECK(t.drive.speed_m_s<0 && t.x<0 && !d.progress() && !d.finished());
    } else if (n=="braking" || n=="brakes" || n=="coast") {
        g.drive(480);
        auto speed=t.drive.speed_m_s,wear=v.brakes();
        g.drive(120,n=="coast" ? TripInput{} : stop);
        if (n=="braking") CHECK(t.braking && t.drive.speed_m_s<speed);
        if (n=="brakes") CHECK(v.brakes()<wear);
        if (n=="coast") CHECK(!t.braking && t.drive.speed_m_s>0 && t.drive.speed_m_s<speed);
    } else if (n=="fuel" || n=="wear" || n=="distance" || n=="gear" || n=="previous" ||
               n=="one_clock" || n=="supports" || n=="odometer" || n=="pedal_range") {
        g.drive(600);
        if (n=="fuel") CHECK(v.used_l()>0 && v.fuel()<1 && std::abs((1-v.fuel())*v.capacity()-v.used_l())<.001);
        if (n=="wear") CHECK(v.tyres()<1 && v.tyres()>.9);
        if (n=="distance") CHECK(std::abs(t.x*1000-d.progress())<1 && t.x>5);
        if (n=="gear") CHECK(t.drive.gear>1 && s.drive.rpm>0);
        if (n=="previous") CHECK(g.t.previous().x<t.x && g.t.previous().drive.tick==600);
        if (n=="one_clock") CHECK(d.race()->tick()==s.tick && s.tick==601);
        if (n=="supports") {
            const auto expected=ride-(9.81/90)*s.cargo/truck().mass_kg;
            CHECK(t.contacts==4 && std::abs(t.z-truck().wheel_radius_m-expected)<.0001);
        }
        if (n=="odometer") CHECK(v.trip_m()>5 && std::abs(v.trip_m()-t.x)<.001);
        if (n=="pedal_range") {
            Game partial;
            partial.load(); partial.drive(600,{{Selector::drive,400,0}});
            CHECK(partial.t.state().x>0 && partial.t.state().x<t.x);
        }
    } else return false;
    return true;
}

bool journey(Name n) {
    if (n=="just_before" || n=="exact_gate" || n=="too_late") {
        Game ref,g;
        ref.load(); ref.drive(4500); CHECK(ref.d.success());
        g.load();
        const auto wanted=g.d.deadline()+(n=="too_late" ? 1u : 0u)-(n=="just_before" ? 1u : 0u);
        CHECK(wanted>ref.d.state().tick);
        g.drive(wanted-ref.d.state().tick,{});
        g.drive(4500);
        CHECK(g.d.state().tick==wanted);
        if (n=="too_late") CHECK(count(g.d,"expired")==1 && !g.d.success() && !g.d.state().received);
        else CHECK(g.d.success() && g.d.transaction_micro()==ref.d.transaction_micro());
        return true;
    }
    if (n=="other_level") {
        Game g(n);
        g.load(); g.drive(3200);
        CHECK(g.t.state().x>213 && !g.d.success() && !g.d.state().received && !count(g.d,"arrived"));
        return true;
    }
    if (n=="distant") {
        Game g("race");
        g.load(); g.drive(4500,{});
        CHECK(!g.t.state().x && g.d.race()->drivers().front().finish && g.d.ahead());
        return true;
    }
    if (n=="restart_paid" || n=="restart_crash") {
        Game g(n=="restart_paid" ? "" : "crash");
        g.load(); g.drive(4500);
        if (n=="restart_paid") CHECK(g.d.success());
        else CHECK(g.d.integrity()<1);
        g=Game();
        CHECK(!g.d.state().tick && !g.d.transaction_micro() && g.d.integrity()==1. && !g.d.vehicle_use()->used_l());
        return true;
    }
    if (n=="timeout" || n=="last_tick") {
        Game g;
        g.load(); g.drive(g.d.deadline()-1,{});
        CHECK(!g.d.finished());
        if (n=="timeout") {
            g.tick();
            CHECK(g.d.finished() && count(g.d,"expired")==1 && g.d.transaction_micro()<0);
        }
        return true;
    }
    if (n=="portal" || n=="last_cell" || n=="window" || n=="window_mismatch") {
        Game g;
        g.load();
        while (g.t.state().x<50 && g.d.state().tick<2000) g.tick();
        if (n=="portal") CHECK(g.t.state().events&crossed);
        if (n=="last_cell") CHECK(g.t.state().region==2 && g.t.previous().region==1);
        if (n=="window" || n=="window_mismatch") {
            auto next=std::make_shared<RoadWindow>();
            auto& cell=next->cells.emplace_back();
            cell.id=n=="window" ? 2 : 1;
            cell.name="last"; cell.levels={0}; cell.level_material={1};
            CHECK(g.t.replace(next)==(n=="window"));
            auto cargo=g.d.state().cargo;
            g.tick();
            CHECK(g.d.state().cargo==cargo && g.t.state().x>50 && g.t.state().region==2);
        }
        return true;
    }
    if (n=="wall" || n=="dent" || n=="blocked" || n=="damage" || n=="no_repeat" || n=="reprice") {
        Game g("crash");
        g.load();
        const auto fee=g.d.fee();
        g.drive(3000);
        if (n=="wall") CHECK(count(g.d,"wall")==1 && !g.d.success());
        if (n=="blocked") CHECK(g.t.state().x<120 && !g.t.state().drive.speed_m_s);
        if (n=="damage") CHECK(g.d.integrity()<1 && g.d.integrity()>0);
        if (n=="reprice") CHECK(g.d.fee()<fee);
        if (n=="no_repeat") CHECK(count(g.d,"damaged")==1 && g.d.state().cargo && !g.d.state().received);
        if (n=="dent") CHECK(std::any_of(g.t.state().dents.begin(),g.t.state().dents.end(),[](auto a){return a!=0;}));
        return true;
    }
    if (n=="competitor" || n=="rival_wins" || n=="runner_up" || n=="rival_income" || n=="reward_gap") {
        Game g("race");
        g.load(); g.drive(n=="competitor" ? 450 : 4500);
        const auto& a=g.d.race()->drivers().front();
        if (n=="competitor") CHECK(a.running(g.d.state().tick) && a.station_m()>125 && a.cab.x>125);
        if (n=="rival_wins") CHECK(a.finish && a.finish<g.d.state().tick && count(g.d,"rival_arrived")==1);
        if (n=="runner_up") CHECK(g.d.success() && g.d.ahead() && g.d.place()==2);
        if (n=="rival_income") CHECK(a.transaction_micro>0 && g.d.transaction_micro()>0);
        if (n=="reward_gap") {
            Game solo;
            solo.load(); solo.drive(4500);
            CHECK(g.d.success() && solo.d.success() && solo.d.transaction_micro()>g.d.transaction_micro());
        }
        return true;
    }
    if (n=="arrive" || n=="receipt" || n=="balance" || n=="once" || n=="intact" ||
        n=="place" || n=="gate" || n=="account" || n=="settled" || n=="pilot") {
        Game g;
        auto& d=g.d;
        auto& s=d.state();
        g.load();
        if (n=="pilot") {
            auto path=freight_trail(plan()).value();
            sim::Cruise pilot;
            while (!d.finished() && s.tick<5500) g.tick(pilot.command(path,g.t.state()));
        } else g.drive(4500);
        CHECK(d.success());
        if (n=="pilot") CHECK(s.tick<5500 && g.t.state().x>197);
        if (n=="arrive") CHECK(count(d,"arrived")==1 && count(d,"delivered")==1);
        if (n=="receipt") CHECK(!s.cargo && s.received==d.order().kilograms);
        if (n=="balance") CHECK(d.transaction_micro()>0 && d.balance_micro()==d.opening_micro()+d.transaction_micro());
        if (n=="once") CHECK(!d.step_world(g.t,gas,Action::drop) && count(d,"paid")==1 && !count(d,"forfeited"));
        if (n=="intact") CHECK(d.integrity()==1. && !count(d,"damaged"));
        if (n=="place") CHECK(d.place()==1 && !d.ahead());
        if (n=="gate") CHECK(g.t.previous().x<197.5 && s.cab.x>=197.5 && d.progress()<205000);
        if (n=="account") CHECK(d.events().back().name=="paid" && d.events().back().tick==s.tick);
        if (n=="settled") CHECK(d.race()->tick()==s.tick && g.t.state().region==2);
        return true;
    }
    return false;
}

bool wheel_cases(Name n) {
    if (!(n=="four" || n=="six" || n=="eight" || n=="wet" || n=="damp" || n=="dry" ||
          n=="rig_slot" || n=="rig_mass" || n=="rig_twice" || n=="rig_late" || n=="rig_short" ||
          n=="material" || n=="wheel_load" || n=="roll")) return false;
    Game g;
    WheelRig r;
    r.slot=truck().slot;
    r.empty_kg=truck().mass_kg;
    r.count=r.supports=n=="four" ? 4 : n=="eight" ? 8 : 6;
    for (unsigned i=0;i<r.count;++i)
        r.mounts[i]={i%2 ? 1. : -1.,i<2 ? 1. : -.5*double(i/2),0,.5,.3,true,i<2,true};
    Grip grip;
    for (auto& row:grip.limit) row.fill(.6f);
    grip.longitudinal.fill(.125f);
    grip.transverse.fill(.0625f);
    if (n=="rig_slot") r.slot++;
    if (n=="rig_mass") r.empty_kg+=1;
    if (n=="rig_late") g.load();
    if (n=="rig_short") r.supports=2;
    if (n=="rig_slot" || n=="rig_mass" || n=="rig_late" || n=="rig_short") {
        CHECK(!g.d.enable_world_wheels(r,grip) && !g.d.wheels());
        return true;
    }
    if (n=="eight") {
        CHECK(!g.d.enable_world_wheels(r,grip)); // At most six live supports per tractor.
        return true;
    }
    CHECK(g.d.enable_world_wheels(r,grip));
    if (n=="rig_twice") CHECK(!g.d.enable_world_wheels(r,grip));
    g.load();
    const auto wet=n=="wet" ? 1. : n=="damp" ? .42 : 0.;
    g.drive(400,gas,wet);
    const auto& w=*g.d.wheels();
    CHECK(w.moisture()==wet && w.wet()==(wet==1));
    CHECK(w.frame().count==r.count && w.frame().support==(1u<<r.count)-1 && !w.frame().missing);
    if (n=="material") CHECK(w.frame().wheel[5].kind==1);
    if (n=="wheel_load") CHECK(w.frame().wheel[3].load>0);
    if (n=="roll") CHECK(g.t.state().x>0 && w.frame().wheel[0].angle!=0);
    return true;
}

bool overlay(Name n) {
    Scene scene;
    const auto b=append_bill(scene,"0101","0200",200);
    auto truck=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    const auto aspect=n=="portrait" ? .75f : 16.f/9;
    auto f=follow(scene,truck,s,s,0,aspect,n=="bonnet");
    BillReading h{Phase::driving,4,6,0,120*125,2037,.9,1.,.25};
    const auto present=[&](std::size_t mesh) {
        return std::any_of(f.frame.commands.begin(),f.frame.commands.end(),[&](const auto& c){return c.mesh==mesh;});
    };
    if (n=="offered") h.phase=Phase::offered;
    if (n=="paid") h.phase=Phase::paid;
    if (n=="failed") h.phase=Phase::failed;
    if (n=="last_minute") h.deadline=7200;
    if (n=="still_early") h.deadline=7201;
    if (n=="blink_off") { h.deadline=7200; h.tick=60; }
    if (n=="zero_time") h.tick=h.deadline+1;
    if (n=="long_time") h.deadline=120*7200;
    if (n=="low") h.fuel=.1;
    if (n=="reserve") h.fuel=.100001;
    if (n=="dry_tank") h.fuel=0;
    if (n=="broken") h.integrity=.5;
    if (n=="negative") h.amount=-459;
    if (n=="large") h.amount=1000000000;
    if (n=="zero_cash") h.amount=0;
    if (n=="zero_progress") h.progress=0;
    if (n=="full") h.progress=1.5;
    if (n=="many") { h.place=10; h.total=12; }
    show_bill(f,b,h,aspect);
    const auto digit=[&](unsigned pos,unsigned value){return present(b.digits+pos*10+value);};
    CHECK(present(b.base) && present(truck.dash) && present(b.status+6));
    if (n=="offered") CHECK(present(b.status) && !present(b.status+1));
    else if (n=="paid") CHECK(present(b.status+2) && !present(b.status+1));
    else if (n=="failed") CHECK(present(b.status+3) && !present(b.status+2));
    else if (n=="last_minute") CHECK(present(b.status+4) && digit(6,1));
    else if (n=="still_early") CHECK(!present(b.status+4) && digit(6,1) && digit(7,0) && digit(8,0));
    else if (n=="blink_off") CHECK(!present(b.status+4) && digit(6,0) && digit(7,5) && digit(8,9));
    else if (n=="zero_time") CHECK(digit(6,0) && digit(7,0) && digit(8,0));
    else if (n=="long_time") CHECK(digit(4,1) && digit(5,2) && digit(6,0));
    else if (n=="clock") CHECK(digit(5,0) && digit(6,2) && digit(7,0) && digit(8,5));
    else if (n=="low") CHECK(present(b.bars+1) && !present(b.bars));
    else if (n=="reserve") CHECK(!present(b.bars+1) && present(b.bars));
    else if (n=="dry_tank") CHECK(!present(b.bars) && !present(b.bars+1));
    else if (n=="broken") CHECK(present(b.bars+3) && !present(b.bars+2));
    else if (n=="negative") CHECK(present(b.status+5) && digit(16,9));
    else if (n=="large") CHECK(digit(9,9) && digit(16,9));
    else if (n=="zero_cash") CHECK(digit(16,0) && !digit(15,0));
    else if (n=="profit") CHECK(digit(13,2) && digit(14,0) && digit(15,3) && digit(16,7) && !present(b.status+5));
    else if (n=="zero_progress") CHECK(!present(b.bars+4));
    else if (n=="full") CHECK(f.transforms.at(b.bars+4)[0]==f.transforms.at(b.base)[0]);
    else if (n=="quarter") CHECK(f.transforms.at(b.bars+4)[0]==f.transforms.at(b.base)[0]*.25f);
    else if (n=="many") CHECK(digit(0,1) && digit(1,0) && digit(2,1) && digit(3,2));
    else if (n=="rank") CHECK(!digit(0,0) && digit(1,4) && !digit(2,0) && digit(3,6));
    else if (n=="portrait" || n=="bonnet") {
        auto m=f.transforms.at(b.base);
        CHECK(m[12]>-1 && m[12]+292*m[0]<0 && m[13]+152*m[5]<1 && m[13]>0);
    } else if (n=="unlit") {
        for (auto c:f.frame.commands) CHECK(c.mesh>=b.end || c.unlit);
    } else return false;
    return true;
}

bool actor(Name n) {
    if (!(n=="hide" || n=="body" || n=="spin" || n=="lights" || n=="day" || n=="invalid_lamps" ||
          n=="base" || n=="outside" || n=="steer" || n=="actor_depth")) return false;
    Scene scene;
    scene.origin={10,2,1};
    TruckRig rig{};
    rig.radius=.5f;
    rig.outside={{1,8,{}},{2,0,{}},{3,8,{},1u<<VisualModel::running}};
    TruckFrame f;
    f.transforms.resize(5);
    for (unsigned i=0;i<5;++i) f.frame.commands.push_back({i,0,{},0});
    const auto lamps=n=="invalid_lamps" ? 32u : n=="lights" ? VisualModel::running : 0u;
    show_driver(f,scene,rig,{20,5,3,0,.2},.8,n!="hide",lamps);
    const auto& c=f.frame.commands;
    if (n=="hide" || n=="invalid_lamps") CHECK(c.size()==2);
    if (n=="outside") CHECK(c.front().mesh==0 && c.back().mesh==4);
    if (n=="day") CHECK(c.size()==4 && c[2].mesh==2);
    if (n=="lights") CHECK(c.size()==5 && c[3].unlit && !c[1].unlit);
    if (n=="body") CHECK(f.transforms[1][12]==10 && f.transforms[1][13]==3);
    if (n=="actor_depth") CHECK(std::abs(f.transforms[1][14]-2.88)<.00001);
    if (n=="base") CHECK(f.transforms[3]==f.transforms[1]);
    if (n=="spin") CHECK(std::abs(f.transforms[2][2])>.9f);
    if (n=="steer") CHECK(std::abs(f.transforms[2][4])>.1f);
    return true;
}
bool devices(Name n) {
    using K=CabKey;
    Player p;
    Mapping m;
    Pad pad;
    Axis a{-1000,0,1000,100};
    if (n=="axis_dead") CHECK(!a.read(-100) && !a.read(100) && a.read(101)>0);
    else if (n=="axis_clip") CHECK(a.read(-10000)==-1000 && a.read(10000)==1000);
    else if (n=="axis_half") CHECK(a.read(550)==500 && a.read(-550)==-500);
    else if (n=="axis_range") { a.high=2000; CHECK(a.read(1050)==500 && a.read(-550)==-500); }
    else if (n=="axis_centre") { a.centre=100; CHECK(a.read(600)==500 && a.read(-500)==-500); }
    else if (n=="axis_reverse") { a.inverted=true; CHECK(a.read(550)==-500 && a.read(-550)==500); }
    else if (n=="axis_limit") {
        a={std::numeric_limits<int>::min(),0,std::numeric_limits<int>::max(),0};
        CHECK(a.read(a.low)==-1000 && a.read(a.high)==1000);
    } else if (n=="bad_dead") { a.dead=1000; CHECK(!a.read(900)); }
    else if (n=="bad_centre") { a.centre=-1001; CHECK(!a.read(900)); }
    else if (n=="gas_only") { pad.gas=32767; CHECK(m.read(pad,0).pedals.throttle==1000); }
    else if (n=="brake_only") { pad.brake=32767; CHECK(m.read(pad,0).pedals.brake==1000); }
    else if (n=="both_pedals") {
        pad.gas=32767; pad.brake=8192;
        auto v=m.read(pad,0).pedals;
        CHECK(v.brake==250 && !v.throttle);
    } else if (n=="pedal_calibration") {
        pad.gas=760; m.gas={0,10,1010,0};
        CHECK(m.read(pad,0).pedals.throttle==750);
    } else if (n=="one_axis_gas" || n=="one_axis_brake" || n=="one_axis_idle") {
        m.single=true;
        pad.gas=pad.brake=10000;
        pad.combined=n=="one_axis_gas" ? 32767 : n=="one_axis_brake" ? -32768 : -1000;
        auto v=m.read(pad,0).pedals;
        CHECK(v.throttle==(n=="one_axis_gas" ? 1000u : 0u));
        CHECK(v.brake==(n=="one_axis_brake" ? 1000u : 0u));
    } else if (n=="turn_limit") { pad.steering=-32768; CHECK(m.read(pad,0).steer==900); }
    else if (n=="pad_reverse") { pad.gas=32767; pad.reverse=true; CHECK(m.read(pad,0).pedals.selector==Selector::reverse); }
    else if (n=="direction") { pad.gas=32767; CHECK(m.read(pad,-3).pedals.brake==1000); }
    else if (n=="unplug" || n=="replug" || n=="focus" || n=="priority") {
        TripControls ctl;
        pad.gas=32767; pad.horn=true; pad.steering=32767;
        ctl.controller(true,m.read(pad,3));
        if (n=="priority") { ctl.keyboard(stop); CHECK(ctl.sample().pedals.brake==1000 && ctl.sample().steer==-900); }
        if (n=="focus") { ctl.focus(false); ctl.controller(true,gas); ctl.focus(true); CHECK(!ctl.sample().pedals.throttle); }
        ctl.controller(false);
        CHECK(!ctl.sample().horn && !ctl.sample().steer && !ctl.sample().pedals.throttle);
        if (n=="replug") { ctl.controller(true,gas); CHECK(ctl.sample().pedals.throttle==1000); }
    } else if (n=="pause" || n=="unpause" || n=="pause_focus" || n=="pause_key") {
        p.press(K::pause);
        CHECK(p.suspended() && !p.apply(gas).pedals.throttle);
        if (n=="pause_focus") { p.focus(false); p.focus(true); CHECK(p.suspended()); }
        if (n=="pause_key") { p.press(K::parking); p.press(K::pause,true); CHECK(!p.parked() && p.paused()); }
        if (n=="unpause") { p.press(K::pause); CHECK(!p.suspended() && p.apply(gas).pedals.throttle==1000); }
    } else if (n=="reset" || n=="confirm" || n=="decline" || n=="reset_pause" || n=="reset_twice") {
        p.press(K::parking);
        p.orbit(.8,2,.1);
        if (n=="reset_pause") p.press(K::pause);
        p.press(K::restart);
        CHECK(p.confirming() && p.suspended());
        if (n=="decline" || n=="reset_pause") {
            CHECK(!p.press(K::cancel) && !p.confirming() && p.parked() && p.paused()==(n=="reset_pause"));
        } else {
            if (n=="reset_twice") CHECK(!p.press(K::restart) && p.confirming());
            CHECK(p.press(K::confirm) && !p.parked() && !p.suspended() && !p.view().orbit);
            CHECK(!p.press(K::confirm));
        }
    } else if (n=="park_toggle" || n=="park_release" || n=="park_hold" || n=="park_moving") {
        Game g;
        g.load();
        if (n=="park_moving") g.drive(460);
        p.press(K::parking); p.press(K::parking,true);
        const auto cmd=p.apply(gas);
        CHECK(p.parked() && !cmd.pedals.throttle && cmd.pedals.brake==1000);
        const auto speed=g.t.state().drive.speed_m_s;
        g.drive(180,cmd);
        if (n=="park_hold") CHECK(!g.t.state().x && g.t.state().braking);
        if (n=="park_moving") CHECK(g.t.state().drive.speed_m_s<speed);
        if (n=="park_release") {
            p.press(K::parking); g.drive(200,p.apply(gas)); CHECK(g.t.state().x>0);
        }
    } else if (n=="auto_centre" || n=="auto_fast") {
        Game g;
        g.load();
        if (n=="auto_fast") g.drive(400);
        g.drive(20,{gas.pedals,1000});
        CHECK(g.t.state().steering>0);
        g.drive(25);
        CHECK(std::abs(g.t.state().steering)<1.e-6);
    } else if (n=="coast_neutral" || n=="coast_gear" || n=="coast_engine") {
        auto v=truck();
        v.mass_kg+=200;
        v.engine_brake_raw=1;
        const auto drift=[&](Selector selector) {
            auto state=sim::initial_drive(v,{},7000).value();
            for (auto k=0;k<25000 && state.speed_m_s>.01;++k) {
                const auto before=state;
                CHECK(sim::step_loaded(v,{},{selector,0,0},{},state));
                CHECK(state.speed_m_s<before.speed_m_s && state.position_m>before.position_m);
            }
            CHECK(state.position_m>5 && state.speed_m_s<=.01);
            return state;
        };
        if (n=="coast_neutral") CHECK(drift(Selector::neutral).gear==1);
        if (n=="coast_gear") CHECK(drift(Selector::drive).gear>1);
        if (n=="coast_engine") CHECK(drift(Selector::drive).position_m<drift(Selector::neutral).position_m);
    } else if (n=="terminal" || n=="overrun") {
        auto v=truck();
        v.final_drive=5;
        auto d=sim::initial_drive(v,{},0).value();
        for (auto i=0;i<24000;++i) CHECK(sim::step_loaded(v,{},gas.pedals,{},d));
        CHECK(d.gear==v.num_gear_raw && d.rpm>0);
        const auto top=d.speed_m_s;
        for (auto i=0;i<1800;++i) CHECK(sim::step_loaded(v,{},gas.pedals,{n=="terminal" ? 0. : -.06},d));
        if (n=="terminal") CHECK(std::abs(d.speed_m_s-top)<.01);
        else CHECK(d.speed_m_s>top);
    } else if (n=="park_slope" || n=="no_traction") {
        p.press(K::parking);
        auto d=sim::initial_drive(truck(),{},n=="park_slope" ? 0 : 4000).value();
        for (unsigned i=0;i<240;++i)
            CHECK(sim::step_loaded(truck(),{},p.apply(gas).pedals,{-.12},d,n=="park_slope" ? 1. : 0.));
        if (n=="park_slope") CHECK(!d.speed_m_s && !d.position_m);
        else CHECK(d.speed_m_s>3.9);
    } else if (n=="late_gate") {
        Game g;
        g.load(); g.drive(g.d.deadline()-1,{});
        g.tick(gas,Action::drop);
        CHECK(count(g.d,"expired")==1 && !count(g.d,"forfeited"));
    } else return false;
    return true;
}

bool camera(Name n) {
    Player p;
    Scene scene;
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.z=1;
    auto start=chase_camera(rig,s,false,{});
    if (n=="look_left" || n=="look_right" || n=="look_return" || n=="look_both" || n=="look_slow" || n=="look_focus") {
        for (int i=0;i<60;++i) p.look(n!="look_right",n=="look_right");
        CHECK(std::abs(p.view().glance)==1.35);
        if (n=="look_left") CHECK(chase_camera(rig,s,true,{p.view()}).target[1]>10);
        if (n=="look_right") CHECK(chase_camera(rig,s,true,{p.view()}).target[1]<-10);
        if (n=="look_slow") { p.look(false,false); CHECK(p.view().glance>1 && p.view().glance<1.35); }
        if (n=="look_focus") { p.focus(false); CHECK(!p.view().glance); }
        if (n=="look_return" || n=="look_both") {
            for (int i=0;i<60;++i) p.look(n=="look_both",n=="look_both");
            CHECK(!p.view().glance);
        }
    } else if (n=="orbit_limit" || n=="zoom_min" || n=="zoom_max" || n=="orbit_invalid" || n=="orbit_reset" ||
               n=="rear_view" || n=="orbit_cab") {
        if (n=="orbit_invalid") { p.orbit(nan_value,2,1); CHECK(!p.view().orbit && !p.view().height); }
        p.orbit(3.141592653589793,0,0);
        if (n=="rear_view") CHECK(chase_camera(rig,s,false,{p.view()}).eye[0]>8);
        if (n=="orbit_cab") CHECK(chase_camera(rig,s,true,{p.view()}).eye==chase_camera(rig,s,true,{}).eye);
        p.orbit(50,-10,-10);
        if (n=="orbit_limit") CHECK(std::abs(p.view().orbit)<3.15 && p.view().height==-1.7);
        if (n=="zoom_min") CHECK(p.view().zoom==.55);
        p.orbit(.1,50,45);
        if (n=="zoom_max") CHECK(p.view().zoom==2.4 && p.view().height==12);
        p.press(CabKey::centre);
        if (n=="orbit_reset") CHECK(chase_camera(rig,s,false,{p.view()}).eye==start.eye);
    } else if (n=="boom" || n=="upper" || n=="behind" || n=="horizon" || n=="follow") {
        RoadWindow w;
        const auto x=n=="behind" ? 3. : -4.;
        const auto z=n=="upper" ? 9. : 0.;
        w.cells.emplace_back().walls.push_back({{{x,-8,z},{x,8,z}}});
        auto camera=chase_camera(rig,s,false,{{},&w});
        if (n=="boom") CHECK(camera.eye[0]>-4 && camera.eye[0]<0);
        if (n=="upper" || n=="behind") CHECK(camera.eye==start.eye);
        if (n=="horizon") {
            s.roll=1; s.drive.speed_m_s=-8;
            CHECK(chase_camera(rig,s,false,{}).eye==start.eye);
        }
        if (n=="follow") {
            s.yaw=1.570796327; s.z+=4;
            CHECK(chase_camera(rig,s,false,{}).eye[1]<-8 && chase_camera(rig,s,false,{}).eye[2]>7);
        }
    } else if (n=="parking_lamp" || n=="pause_banner" || n=="confirm_banner") {
        auto f=follow(scene,rig,s,s,1,1,false,nullptr,{{},nullptr,true,true,n=="confirm_banner"});
        auto has=[&](auto mesh){return std::any_of(f.frame.commands.begin(),f.frame.commands.end(),
            [&](const auto& c){return c.mesh==mesh && c.unlit;});};
        CHECK(has(rig.park) && has(rig.pause)!=(n=="confirm_banner") && has(rig.restart)==(n=="confirm_banner"));
    } else return false;
    return true;
}

bool timing(Name n) {
    if (!(n=="hz30" || n=="hz60" || n=="jitter" || n=="backlog" || n=="hz144")) return false;
    Game ref,game;
    ref.load(); game.load();
    FrameClock clock({});
    const unsigned fps=n=="hz30" ? 30 : n=="hz60" ? 60 : n=="hz144" ? 144 : n=="backlog" ? 1 : 9;
    unsigned shifts=0;
    for (unsigned i=0;i<fps*6;++i) {
        auto span=(i+1)*1000000000ull/fps-i*1000000000ull/fps;
        if (n=="jitter") span=i%2 ? span-100000000 : span+100000000;
        do {
            auto batch=clock.advance(span,12).value();
            span=0;
            while (batch--) {
                const auto cmd=game.d.state().tick%177<150 ? gas : stop;
                const auto before=game.t.state().drive.gear;
                game.tick(cmd);
                if (game.t.state().drive.gear!=before) ++shifts;
            }
        } while (clock.pending());
    }
    for (unsigned k=1;k<=720;++k) ref.tick(k%177<150 ? gas : stop);
    CHECK(game.d.state().tick==721 && game.t.state().x==ref.t.state().x && shifts>0);
    CHECK(game.t.state().drive.gear==ref.t.state().drive.gear && game.d.progress()==ref.d.progress());
    CHECK(game.d.vehicle_use()->used_l()==ref.d.vehicle_use()->used_l());
    return true;
}

bool pickup(Name n) {
    if (!(n=="clear_pad" || n=="shift_pad" || n=="pad_price" || n=="pad_edge" ||
          n=="pad_address" || n=="pad_room" || n=="pad_floor" || n=="pad_stop" || n=="pad_side" || n=="pad_narrow")) return false;
    auto r=plan();
    r.metres=205;
    auto cells=std::make_shared<RoadWindow>();
    auto& cell=cells->cells.emplace_back();
    cell.id=1; cell.name=n=="pad_room" ? "wrong" : "first";
    if (n!="pad_floor") { cell.levels={0}; cell.level_material={1}; }
    if (n!="clear_pad") cell.walls.push_back({{{-1.55,-4,0},{-1.55,4,0}}});
    Passage pavement;
    pavement.world=cells;
    DepotMap map;
    map.sites.push_back({17,n=="pad_address" ? 102u : 101u,{{0,0,0},1,0,n=="pad_edge" ? 1. : 3.,5,2,101},0,true});
    if (n=="pad_stop") r.marks[1].mm=1000;
    if (n=="pad_side" || n=="pad_narrow") {
        r.marks[1].flags=10; r.marks[1].width_m=n=="pad_side" ? 12 : 4;
        cell.walls={Barrier{{{-10,0,0},{15,0,0}}},Barrier{{{12,-4,0},{12,-1,0}}}};
    }
    const auto ready=place_at_depot(r,map,truck(),pavement);
    if (n=="clear_pad") CHECK(ready && r.marks[0].xyz[0]==0 && r.length()==205000);
    else if (n=="shift_pad") CHECK(ready && r.marks[0].xyz[0]==1.25 && r.marks[1].mm==48750 && r.legs[0].end_mm==48750);
    else if (n=="pad_price") CHECK(ready && r.pricing->load_m==205 && r.metres==203.75 && r.length()==203750);
    else if (n=="pad_side") CHECK(ready && r.marks[0].xyz[1]==1.5 && r.marks[1].xyz[1]==1.5 && r.marks.back().xyz[1]==0);
    else CHECK(!ready && r.marks[0].xyz[0]==0 && r.length()==205000);
    return true;
}

int starts(const char* root) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto catalog=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto map=std::get<DepotMap>(assets::depot_map(dir,catalog));
    const auto& v=catalog.vehicles.at(21);
    assets::WorldStream world(dir,catalog);
    std::string room;
    Passage pavement;
    const Product item{"ITEM",0,Body::truck,5.,.25,100,.8,.75};
    for (unsigned town=0;town<freight_towns;++town) for (unsigned bay=1;bay<=4;++bay) {
        const auto gate=town*100+bay;
        for (unsigned target=0;target<freight_towns;++target) {
            if (target==town) continue;
            Order o;
            o.from=sim::depot_code(gate); o.to=sim::depot_code(100*target);
            o.bill=Waybill{item.label(),v.slot,0,1000000000,40000000000ull,0,0,item};
            auto route=std::get<Itinerary>(assets::plan(catalog,o,0));
            CHECK(sim::connect_depots(route,map));
            const auto initial=route.marks.front().xyz;
            const auto before=route.length();
            if (room!=route.legs.front().room) {
                room=route.legs.front().room;
                auto loaded=world.load(room,{2,0,1,0,false});
                pavement.world=std::get<assets::WorldFrame>(loaded).road;
            }
            const auto cost=route.pricing->load_m;
            const auto ready=place_at_depot(route,map,v,pavement);
            std::cout << gate << ' ' << target << ' ' << room << ' ';
            if (!ready) { std::cout << "-1\n"; continue; }
            CHECK(route.pricing->load_m==cost && route.length()<=before);
            auto d=std::get<Delivery>(Delivery::create(o,route,v));
            CHECK(d.enable_race({},{}));
            const auto& c=d.state().cab;
            auto trip=Trip::create(v,pavement,{c.x,c.y,c.z,pickup_heading(route)});
            CHECK(trip && trip->state().contacts==4 && d.step_world(*trip,{},Action::load));
            CHECK(d.state().cargo && d.state().phase==Phase::driving);
            const auto* site=sim::depot_at(map,{c.x,c.y,c.z});
            CHECK(site && site->code==gate);
            const auto distance=std::hypot(c.x-initial[0],c.y-initial[1]);
            const auto begin=c;
            for (unsigned tick=0;tick<60;++tick) CHECK(d.step_world(*trip,gas));
            CHECK(!d.finished() && d.integrity()==1. && std::hypot(c.x-begin.x,c.y-begin.y)>.05);
            std::cout << std::llround(distance*1000) << '\n';
        }
    }
    return 0;
}

bool test(Name n) {
    return pickup(n) || devices(n) || camera(n) || timing(n) || path(n) || reject(n) || driving(n) || journey(n) || wheel_cases(n) || actor(n) || overlay(n);
}
} // namespace
int main(int argc,char** argv) {
    if (argc==3 && Name(argv[1])=="--starts") return starts(argv[2]);
    return atomic_main(argc,argv,test);
}
