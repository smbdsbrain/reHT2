#include "service_stand.hpp"
#include "patrol_world.hpp"
#include "device_fleet.hpp"

#include <reht2/session/hud.hpp>
#include <reht2/sim/freight.hpp>

namespace {
using namespace service_stand;
using namespace reht2;
using namespace model;
using namespace session;
using Name=std::string_view;

constexpr unsigned suppress=button(Part::suppression);
constexpr unsigned scan=button(Part::scanner);
constexpr unsigned radar=button(Part::detector);
constexpr unsigned paint=button(Part::paint);
constexpr unsigned horn=button(Part::horn);
auto parts(unsigned mask) { return sim::Equipment::from_buttons(mask).value(); }
auto make(unsigned mask=0) { return U::create(truck(),1.,parts(mask)).value(); }
auto burning(unsigned used=0,unsigned age=5*hz,bool installed=true) {
    C c;
    c.fire=Fire::burning;
    c.fire_ticks=age;
    if (installed) c.equipment=parts(suppress);
    c.charges_used=used;
    return U::resume(truck(),c).value();
}

bool hits(Name n) {
    auto u=make();
    auto glass=make(button(Part::glass));
    const auto frame=parts(button(Part::frame));
    if (n=="frame_below") CHECK(sim::after_impact(1.,.5,frame.cargo_impulse(6.6))==1.);
    else if (n=="frame_above") CHECK(std::abs(sim::after_impact(1.,.5,frame.cargo_impulse(7.))-.979)<1e-10);
    else if (n=="frame_clear") CHECK(std::abs(sim::after_impact(1.,.5,u.equipment().cargo_impulse(7.))-.93)<1e-10);
    else if (n=="glass_plain") CHECK(u.shot(1.,32200) && u.burning());
    else if (n=="glass_stop") CHECK(!glass.shot(1.,32200) && !glass.burning());
    else if (n=="glass_hot") CHECK(glass.shot(1.,32767) && !glass.shot(1.,32767));
    else if (n=="glass_zero") CHECK(!u.shot(0.,32767) && !u.shot(10.,0));
    else if (n=="glass_invalid") CHECK(!u.shot(-1.,32767) && !u.shot(1.,32768));
    else if (n=="hit_small") CHECK(!u.hit(1.999,1,0) && !u.condition().extended());
    else if (n=="hit_threshold") CHECK(u.hit(2.,1,0) && u.condition().damage_ppb[0]==16666667);
    else if (n=="hit_rear") CHECK(!u.hit(20.,-1.,0) && !u.hit(3,0,1));
    else if (n=="hit_angle") {
        CHECK(u.hit(7.,1,-.36));
        CHECK(u.condition().damage_ppb[0]==50000000 && u.condition().damage_ppb[2]==100000000);
    } else if (n=="hit_side") CHECK(!u.hit(30,1,1.75) && u.hit(30,1,-1.749) && u.engine()==1.);
    else if (n=="hit_first") CHECK(u.hit(100,1,.359) && u.engine()==1. && u.condition().damage_ppb[0]==333366667);
    else if (n=="hit_second") CHECK(u.hit(50,1,0) && u.hit(50,1,0) && u.engine()==.5);
    else if (n=="hit_third") CHECK(u.hit(50,1,0) && u.hit(50,1,0) && u.hit(50,1,0) && u.engine()==0.);
    else if (n=="hit_cap") CHECK(u.hit(100,1,1) && u.condition().damage_ppb[2]==C::full && u.condition().valid());
    else if (n=="hit_stale") CHECK(u.hit(2,1,0) && !u.hit(2,-1,0) && u.condition().damage_ppb[0]==16666667);
    else if (n=="hit_exact") {
        CHECK(u.hit(21,1,0) && u.condition().damage_ppb[0]==333333333);
        auto loaded=U::resume(truck(),u.condition()).value();
        CHECK(loaded.hit(30,1,0) && loaded.engine()==.5);
    }
    else if (n=="hit_bad") CHECK(!u.hit(std::numeric_limits<double>::infinity(),1,1));
    else if (n.substr(0,7)=="torque_") {
        auto a=*sim::initial_drive(truck(),{},10000),b=a;
        const DriverInput throttle{Selector::drive,500,0};
        C c;
        c.engine_ppb=n=="torque_zero" ? 0 : C::full/2;
        if (n=="torque_boost") c.equipment=parts(button(Part::engine));
        const auto worn=U::resume(truck(),c).value();
        auto effort=worn.load(0);
        if (n=="torque_bad") {
            effort.engine=1.1;
            CHECK(!sim::step_loaded(truck(),{},throttle,effort,a) && a.tick==b.tick);
        } else {
            CHECK(sim::step_loaded(truck(),{},throttle,worn.equipment().load(0),a));
            CHECK(sim::step_loaded(truck(),{},throttle,effort,b) && b.speed_m_s<a.speed_m_s);
        }
    } else return false;
    return true;
}

bool fire(Name n) {
    if (n.substr(0,5)!="fire_") return false;
    auto u=make();
    if (n=="fire_start") CHECK(u.ignite() && u.fire()==Fire::burning);
    else if (n=="fire_repeat") {
        CHECK(u.ignite(false));
        u.fire_tick();
        CHECK(!u.ignite() && u.condition().fire_ticks==1 && u.fire()==Fire::heating);
    } else if (n=="fire_near" || n=="fire_break" || n=="fire_far") {
        for (unsigned i=0;i<5*hz;++i) CHECK(!u.near_fire(9.999));
        if (n=="fire_break") CHECK(!u.near_fire(10) && !u.near_fire(0) && !u.burning());
        else if (n=="fire_far") CHECK(!u.near_fire(-.01) && !u.near_fire(100.));
        else CHECK(u.near_fire(9.999) && u.fire()==Fire::heating);
    } else if (n=="fire_hold") {
        auto v=burning(0,5*hz-1);
        v.fire_tick();
        CHECK(v.burning() && v.charges()==4);
    } else if (n=="fire_delayed") {
        auto v=burning();
        CHECK(v.step({}, {},0) && v.charges()==3 && v.fire()==Fire::cooling);
    } else if (n=="fire_suppressed") {
        auto v=burning();
        CHECK(v.extinguish() && !v.extinguish() && v.charges()==3);
    } else if (n=="fire_free") CHECK(u.ignite() && u.extinguish(false) && u.fire()==Fire::cooling);
    else if (n=="fire_empty") CHECK(u.ignite() && !u.extinguish() && u.burning());
    else if (n=="fire_60" || n=="fire_burnt") {
        auto v=burning(0,60*hz-1,false);
        v.fire_tick();
        CHECK(v.burning() && v.condition().valid());
        if (n=="fire_burnt") {
            v.fire_tick();
            CHECK(v.fire()==Fire::burnt && v.condition().valid() && !v.ignite());
        }
    } else if (n=="fire_cooling" || n=="fire_restart") {
        C c;
        c.fire=Fire::cooling;
        c.fire_ticks=5*hz-1;
        auto v=*U::resume(truck(),c);
        v.fire_tick();
        CHECK(!v.ignite() && v.fire()==Fire::cooling);
        if (n=="fire_restart") { v.fire_tick(); CHECK(v.ignite()); }
    } else if (n=="fire_fuel" || n=="fire_engine") {
        CHECK(u.ignite());
        for (unsigned i=0;i<hz;++i) u.fire_tick();
        if (n=="fire_fuel") CHECK(u.condition().fuel_ppb==996666667 && !u.used_l());
        else CHECK(u.condition().engine_ppb==983333333 && u.devices().engine_warning);
    } else if (n=="fire_invalid") {
        auto v=burning();
        CHECK(!v.step({}, {},101) && v.charges()==4 && v.condition().fire_ticks==5*hz);
    } else if (n.substr(0,11)=="fire_charge") {
        const auto count=static_cast<unsigned>(n.back()-'0');
        auto v=burning(count-1);
        v.fire_tick();
        CHECK(!v.burning() && v.charges()==4-count && v.condition().valid());
        CHECK(v.equipment().has(Part::suppression)==(count!=4));
    } else if (n=="fire_fifth") {
        auto v=make(suppress);
        for (unsigned i=0;i<4;++i) {
            CHECK(v.ignite());
            for (unsigned j=0;j<2*(5*hz+1);++j) v.fire_tick();
            CHECK(v.fire()==Fire::clear && v.charges()==3-i);
        }
        CHECK(v.ignite());
        for (unsigned j=0;j<=5*hz;++j) v.fire_tick();
        CHECK(v.burning() && !v.charges());
    } else return false;
    return true;
}

bool service(Name n) {
    if (n.substr(0,8)!="service_") return false;
    Stand s;
    s.u=burning(2);
    s.u.fire_tick();
    CHECK(s.u.hit(7,1,.5) && s.u.hit(100,1,0) && s.u.hit(100,1,0));
    auto c=s.u.condition();
    if (n=="service_911" || n=="service_empty") {
        const bool ok=n=="service_911";
        CHECK(s.u.repair(sim::Help::emergency,ok ? rich : 0)==ok);
        CHECK(s.u.charges()==1 && (ok ? s.u.engine()==1 && !s.u.devices().repair_cost[2] : c==s.u.condition()));
        return true;
    }
    s.open(south);
    if (n=="service_swap") {
        CHECK(s.key(A::option,16)==R::ok && s.key(A::pay)==R::paid && !s.u.charges());
        CHECK(s.at({})!=R::paid);
        s.buy(16);
        CHECK(s.u.charges()==4);
        return true;
    }
    const unsigned i=n=="service_cab" ? 2 : 0;
    CHECK(s.key(A::repair,i)==R::ok && s.v.quote()==s.u.devices().repair_cost[i]*unit);
    if (n=="service_cancel") CHECK(s.key(A::cancel)==R::cancelled && s.u.condition()==c);
    else if (n=="service_short") {
        s.money=s.v.quote()-1;
        CHECK(s.key(A::pay)==R::funds && s.u.condition()==c);
    } else {
        CHECK(s.key(A::pay)==R::paid && !s.u.devices().repair_cost[i]);
        if (i==2) CHECK(s.u.engine()<.5 && s.u.devices().repair_cost[0]);
        else if (n=="service_hold") CHECK(s.u.charges()==1 && s.u.fire()==Fire::clear);
        else CHECK(s.u.engine()==1. && s.u.devices().repair_cost[2]);
    }
    return true;
}

bool display(Name n) {
    if (n.substr(0,4)!="hud_") return false;
    C c;
    const auto tyres=button(n=="hud_dirt" ? Part::dirt_tyres : Part::road_tyres);
    c.equipment=parts(tyres|button(Part::engine)|button(Part::ventilation)|horn);
    if (n=="hud_half") c.brakes_ppb=c.engine_ppb=c.tyres_ppb=C::full/2;
    else if (n=="hud_low" || n=="hud_dirt" || n=="hud_road") c.brakes_ppb=c.engine_ppb=c.tyres_ppb=C::full/2-1;
    else if (n=="hud_healthy") c.engine_ppb=990000000;
    else if (n=="hud_warning") c.engine_ppb=989999999;
    else if (n=="hud_cost") { c.damage_ppb[2]=250000000; c.engine_ppb=999999999; }
    const auto p=U::resume(truck(),c)->devices();
    if (n=="hud_full") CHECK(p.lit==p.installed && p.bars[3]==76 && p.bars[2]==76);
    else if (n=="hud_half") CHECK(p.lit==p.installed && !p.brake_warning && p.bars[0]==38);
    else if (n=="hud_low") CHECK(p.lit==horn && p.bars[2]==37 && p.brake_warning);
    else if (n=="hud_healthy") CHECK(!p.engine_warning && p.repair_cost[0]==50);
    else if (n=="hud_warning") CHECK(p.engine_warning && p.repair_cost[0]==50);
    else if (n=="hud_cost") CHECK(p.repair_cost[2]==1250 && p.bars[3]==57 && !p.repair_cost[0]);
    else CHECK(!(p.lit&tyres) && (p.installed&tyres));
    return true;
}

bool sensors(Name n) {
    auto e=parts(0);
    if (n=="horn_light") CHECK(e.horn(3999,true,true).sound==Horn::light);
    else if (n=="horn_heavy") CHECK(e.horn(4000,true,true).sound==Horn::heavy);
    else if (n=="horn_bonus") {
        const auto sound=parts(horn).horn(1000,true,true);
        CHECK(sound.sound==Horn::enhanced && sound.radius==15 && sound.volume==1);
    } else if (n=="horn_mute") CHECK(parts(horn).horn(5000,true,true,true).sound==Horn::silent);
    else if (n=="horn_off") CHECK(parts(horn).horn(5000,false,false).volume==0.);
    else if (n=="horn_cabin") CHECK(e.horn(2000,true,false).volume==.5 && !e.horn(2000,true,false).radius);
    else if (n=="radar_none") CHECK(!e.signal(.8) && !parts(radar).signal(0));
    else if (n=="radar_near") CHECK(parts(radar).signal(.001)==1 && !parts(radar).signal(-.01));
    else if (n=="radar_half") CHECK(parts(radar).signal(.5)==2 && parts(radar).signal(.75)==3);
    else if (n=="radar_max") CHECK(parts(radar).signal(1.)==4);
    else if (n.substr(0,6)=="radar_") {
        sim::SpeedChecks meter;
        CHECK(meter.prepare({SpeedCamera{0,0,500,65,1,0,0,15,20}},500));
        const bool stealth=n=="radar_paint" || n=="radar_before" || n=="radar_after";
        TruckPose cab{};
        if (n=="radar_direction") cab.yaw=3.14;
        if (n=="radar_before" || n=="radar_after") cab.x=-15.;
        meter.observe(1,cab,0,n=="radar_meter" ? 65./3.6 : 20.,stealth);
        if (n=="radar_paint" || n=="radar_direction") CHECK(!meter.spent() && !meter.warning(1));
        else if (n=="radar_ticket") CHECK(meter.spent()==250000000 && meter.warning(1));
        else if (n=="radar_after") {
            meter.observe(61,{},1,100,true);
            CHECK(!meter.warning(61) && !meter.spent());
        } else CHECK(meter.warning(60) && !meter.warning(61) && !meter.spent());
    } else if (n.substr(0,7)=="patrol_") {
        patrol_world::World w;
        CHECK(w.add({{0,0,55.,0.,72}}));
        w.flow.paint(n!="patrol_plain");
        w.player.cab={97.,5.,0.,0.};
        w.player.speed=20.001;
        if (n=="patrol_far") w.player.cab.x=160;
        if (n=="patrol_close") w.player.cab.x=70;
        if (n=="patrol_bad") w.cars[0].patrol->condition=.3;
        if (n=="patrol_red") w.flow.report_violation();
        w.run(1);
        if (n=="patrol_plain") CHECK(w.flow.patrols().detected==1);
        else if (n=="patrol_far" || n=="patrol_bad") CHECK(!w.flow.signal() && !w.flow.patrols().detected);
        else if (n=="patrol_red") CHECK(w.flow.patrols().warning && !w.flow.patrols().detected);
        else if (n=="patrol_close") CHECK(parts(radar).signal(w.flow.signal())==1);
        else if (n=="patrol_remove") {
            w.flow.paint(false);
            w.run(1);
            CHECK(w.flow.patrols().detected==1);
        } else CHECK(w.flow.signal()>0 && !w.flow.patrols().detected && w.cars[0].patrol->post_kmh==72);
    } else return false;
    return true;
}

const Product ordinary{"ITEM",5,Body::truck,5.,.25,100,.8,.75};
const Product hidden{"ALT",6,Body::truck,8.,.25,150,.7,.5,false,true};
const Product second{"NEXT",7,Body::truck,12.,.3,200,.6,.35,false,true};
const Product small{"CAR",8,Body::car,5.,.1,100,.9,.6,false,true};
const std::vector<Product> products{small,ordinary,hidden,second};
bool risk(Name n) {
    if (n.substr(0,5)!="risk_") return false;
    auto item=ordinary;
    if (n=="risk_car") item.body=Body::car;
    if (n=="risk_fuel") item.fuel=true;
    const auto p=sim::disguise(item,products,n=="risk_equal" ? 250000 : n=="risk_low" ? 1 :
        n=="risk_high" ? 1000001 : 250001,n=="risk_miss" ? 3 : 7,n=="risk_wrap" ? 3 : 0);
    if (n=="risk_fuel" || n=="risk_low" || n=="risk_equal" || n=="risk_high" || n=="risk_miss")
        CHECK(!p.disguised() && p.id==5);
    else if (n=="risk_wrap") CHECK(p.id==7 && p.declared_id==5);
    else if (n=="risk_car") CHECK(p.disguised() && p.id==8);
    else if (n=="risk_body") CHECK(p.id==6 && p.body==Body::truck);
    else if (n=="risk_empty") CHECK(!sim::disguise(item,{small},300000,2,0).illegal);
    else if (n=="risk_legal") CHECK(!sim::disguise(ordinary,{ordinary},300000,2,0).illegal);
    else if (n=="risk_raw") CHECK(!sim::offer(truck(),hidden,1000));
    else if (n=="risk_terms") {
        auto a=sim::offer(truck(),p,1000),b=sim::offer(truck(),ordinary,1000);
        CHECK(a && b && a->kg!=b->kg && a->rate!=b->rate && a->resistance==hidden.resistance);
    } else if (n=="risk_mask") CHECK(p.label()==ordinary.key && p.key==hidden.key);
    else if (n=="risk_scanner") CHECK(p.shown_id(false,1)==5 && !ordinary.disguised());
    else if (n=="risk_odd") CHECK(p.shown_id(true,1)==6);
    else if (n=="risk_even") CHECK(p.shown_id(true,2)==5);
    else return false;
    return true;
}

bool journey(Name n) {
    if (n.substr(0,5)!="trip_") return false;
    const bool masked=n=="trip_scanner" || n=="trip_hidden";
    auto g=trip(masked ? sim::disguise(ordinary,products,500000,2,0) : ordinary);
    const bool crash=n=="trip_frame";
    CHECK(g.enable_race(crash ? std::vector<Fence>{{{10,-20,0},{10,20,0}}} : std::vector<Fence>{},{}));
    C c;
    c.equipment=parts(n=="trip_paint" ? paint|radar : n=="trip_scanner" ? scan :
                      n=="trip_horn" ? horn : n=="trip_snorkel" ? button(Part::snorkel) :
                      crash ? button(Part::suspension) : radar);
    if (n=="trip_fire" || n=="trip_four") c=burning(n=="trip_four" ? 3 : 0).condition();
    CHECK(g.resume_fuel(c));
    if (n=="trip_paint" || n=="trip_camera")
        CHECK(g.enable_radars({{1,0,200000,60,1,0,1,5,5}}));
    if (n=="trip_water" || n=="trip_snorkel" || n=="trip_level" || n=="trip_dry" || n=="trip_wrong") {
        RoadWater w;
        w.lower=true;
        WaterZone z;
        z.level=n=="trip_level" ? 0. : n=="trip_dry" ? -.01 : .01;
        w.rooms[n=="trip_wrong" ? "other" : "unit"].push_back(z);
        CHECK(g.enable_water(w) && !g.enable_water(w));
    }
    CHECK(!g.ignite() && !g.horn(true));
    g.step(DepotAction::load);
    g.step(DepotAction::none,DriveKey::release);
    if (n=="trip_water" || n=="trip_snorkel") CHECK(g.finished() && g.events().back().name=="submerged");
    else if (n=="trip_dry" || n=="trip_wrong" || n=="trip_level") CHECK(!g.finished());
    else if (n=="trip_horn") {
        CHECK(g.horn(true) && dashboard(g).devices->horn.sound==Horn::enhanced);
        CHECK(g.horn(false) && dashboard(g).devices->horn.sound==Horn::silent);
    } else if (n=="trip_camera" || n=="trip_paint") CHECK(dashboard(g).radar==(n=="trip_camera"));
    else if (masked) {
        while (g.state().tick<hz && !g.finished()) g.step(DepotAction::none,DriveKey::release);
        const auto h=dashboard(g);
        CHECK(h.order && h.order->shown_id==(n=="trip_scanner" ? 6u : 5u));
        CHECK(h.devices->scanner==(n=="trip_scanner") && g.shipment().resistance==hidden.resistance);
    } else if (n=="trip_fire" || n=="trip_four") {
        const bool last=n=="trip_four";
        CHECK(g.events().back().name==(last ? "suppression_empty" : "suppressed"));
        CHECK(g.devices().charges==(last ? 0u : 3u));
    } else if (crash) {
        while (!g.finished() && g.state().tick<2000 && !g.race()->damage_speed())
            g.step(DepotAction::none,DriveKey::up);
        const auto dv=g.race()->damage_speed();
        CHECK(dv>2 && g.vehicle_use()->condition().damage_ppb[0]>0);
        CHECK(g.integrity()==sim::after_impact(1,ordinary.resistance,.3*dv));
    } else CHECK(g.ignite() && g.events().back().name=="fire" && !g.ignite() && dashboard(g).devices->fire==Fire::burning);
    return true;
}

bool save(Name n) {
    if (n.substr(0,5)!="save_") return false;
    auto g=trip();
    C c;
    c.engine_ppb=987654321;
    if (n=="save_fire") c=burning(0,0,false).condition();
    if (n=="save_cool" || n=="save_charge" || n=="save_drop") {
        c=burning(2).condition();
        c.fire_ticks=0;
        c.fire=n=="save_cool" ? Fire::cooling : Fire::clear;
    }
    const bool bad=n=="save_clock" || n=="save_kind" || n=="save_drop" || n=="save_high" || n=="save_bad_charge";
    CHECK(g.enable_race({},{}) && g.resume_fuel(c));
    g.step(DepotAction::load);
    while (!g.finished() && g.state().tick<8000) {
        if (n=="save_still" && g.progress()>180000 && !g.vehicle_use()->burning()) CHECK(g.ignite());
        g.step();
    }
    CHECK(g.success());
    auto company=Employment::after(g).value();
    constexpr CompanyInputs inputs{11,22,33,44};
    sim::Market::Fleet fleet(1);
    fleet[0].kind=VehicleKind::lorry;
    fleet[0].trucker=true;
    fleet[0].price=100;
    auto bytes=company.save(inputs);
    CHECK(!bytes.empty() && bytes.at(4)==7 && valid_company_file({bytes.data(),bytes.size()}));
    if (bad) {
        const auto start=bytes.size()-4-36-24-16;
        if (n=="save_drop") bytes.at(start+18)=0;
        else if (n=="save_kind") bytes.at(start+8)=5;
        else if (n=="save_high") bytes.at(start+3)=255;
        else if (n=="save_bad_charge") bytes.at(start+4)=4;
        else bytes.at(start+12)=1;
        const auto hash=session::detail::checksum({bytes.data(),bytes.size()-4});
        for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=static_cast<std::uint8_t>(hash>>(8*i));
        CHECK(valid_company_file({bytes.data(),bytes.size()}));
        CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({bytes.data(),bytes.size()},inputs,fleet)));
    } else {
        const auto loaded=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},inputs,fleet));
        CHECK(loaded.save(inputs)==bytes && loaded.condition()==g.vehicle_use()->condition());
        auto v=U::resume(truck(),*loaded.condition()).value();
        if (n=="save_still" || n=="save_fire") CHECK(v.burning() && v.condition().fire_ticks);
        else if (n=="save_engine") CHECK(v.condition().engine_ppb==c.engine_ppb);
        else CHECK(v.charges()==2);
    }
    return true;
}

bool controls(Name n) {
    const bool gps=n.substr(0,4)=="gps_";
    if (!gps && n.substr(0,5)!="hold_") return false;
    auto g=trip();
    CHECK(g.enable_race({},{}));
    CHECK(g.enable_fuel(1,parts(n=="gps_off" ? 0 : gps ? button(Part::navigator) : horn)));
    if (gps) {
        RoadField field;
        field.to=g.route().to;
        field.goal=g.route().marks.back().xyz;
        RoadLink link;
        link.high={n=="gps_ahead" ? 200. : 0.,n=="gps_left" ? 200. : n=="gps_right" ? -200. : 0.,0.};
        if (link.high==Location{}) link.high=field.goal;
        link.marks={{{},0},{link.high,200}};
        if (link.high[1]<0) std::swap(link.low[1],link.high[1]);
        link.front.remaining=-1;
        link.back.factor=1;
        if (n=="gps_unreachable") link.back.remaining=-1;
        field.links.push_back(link);
        CHECK(g.enable_navigation(std::move(field),true));
        if (n=="gps_offer") { CHECK(!dashboard(g).navigator); return true; }
        g.step(DepotAction::load);
        if (n=="gps_cancel") g.step(DepotAction::drop);
        const auto nav=dashboard(g).navigator;
        if (n=="gps_off" || n=="gps_cancel" || n=="gps_unreachable") CHECK(!nav);
        else {
            CHECK(nav && nav->remaining_mm==200000);
            if (n=="gps_ahead") CHECK(nav->forward==1. && nav->left==0.);
            else CHECK(nav->forward==0. && nav->left==(n=="gps_left" ? 1. : -1.));
        }
    } else {
        g.step(DepotAction::load);
        CHECK(g.horn(true) && g.horn(true));
        g.step(DepotAction::none,DriveKey::release);
        if (n=="hold_cancel") g.step(DepotAction::drop);
        else if (n!="hold_horn") {
            CHECK(g.horn(false));
            if (n=="hold_repress") CHECK(g.horn(true));
        }
        CHECK((dashboard(g).devices->horn.sound!=Horn::silent)==(n=="hold_horn" || n=="hold_repress"));
    }
    return true;
}

bool run(Name n) {
    return hits(n) || fire(n) || service(n) || display(n) || sensors(n) || risk(n) || journey(n) || save(n) || controls(n);
}
}
int main(int argc,char** argv) {
    if (argc==4 && Name{argv[1]}=="--fleet") return device_fleet(argv[2],argv[3]);
    return atomic_main(argc,argv,run);
}
