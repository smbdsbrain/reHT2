#include "train_stand.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/sim/wheels.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/session/keys.hpp>
#include <reht2/session/trip_tape.hpp>
#include <reht2/sim/roam.hpp>
#include <reht2/sim/trip.hpp>
#include <algorithm>
#include <iostream>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using namespace presentation;
using Name=std::string_view;
constexpr DriverInput full{Selector::drive,1000,0};
constexpr auto invalid=std::numeric_limits<double>::quiet_NaN();

bool near(double a,double b,double e=.000001) { return std::abs(a-b)<e; }

Passage platform(double z=0) {
    auto cells=std::make_shared<RoadWindow>();
    auto& c=cells->cells.emplace_back();
    c.id=1; c.name="road";
    c.levels={z}; c.level_material={1};
    Passage p; p.world=cells;
    return p;
}

struct Bench {
    VehicleSpec v=service_stand::truck();
    Passage road=platform();
    TripState s=sim::spawn(v,road,{0,0,0}).value();
    sim::RoadLoad load{};
    void advance(unsigned count,DriverInput input={}) {
        while (count--) CHECK(sim::step_trip(v,road,{input},s,&load));
    }
    double height() const { return s.z-v.wheel_radius_m; }
};

bool pressure(Name n) {
    Bench b;
    auto& l=b.load;
    auto& s=b.s;
    if (n=="empty") { b.advance(100); return near(b.height(),ride) && !s.air_trim; }
    if (n=="kit") return sim::Equipment::from_buttons(button(Part::suspension))->load(0).air_suspension;
    if (n=="frame") return !sim::Equipment::from_buttons(button(Part::frame))->load(0).air_suspension;
    if (n=="impact") return near(sim::Equipment::from_buttons(button(Part::suspension))->cargo_impulse(15),4.5);
    if (n=="cabin") return sim::Equipment::from_buttons(button(Part::suspension))->body_impulse(15)==15;
    if (n=="both") return near(sim::Equipment::from_buttons(button(Part::suspension)|button(Part::frame))->cargo_impulse(10),.9);
    if (n=="invalid" || n=="negative" || n=="bad_trim" || n=="limit") {
        if (n=="bad_trim") s.air_trim=invalid;
        if (n=="limit") s.air_trim=.151;
        if (n=="invalid") l.payload_ratio=invalid;
        if (n=="negative") l.payload_ratio=-.1;
        return !sim::step_trip(b.v,b.road,{full},s,&l) && !s.drive.tick && !s.x;
    }
    l.payload_ratio=.5;
    if (n=="passive" || n=="lower_stop" || n=="unload" || n=="install") {
        if (n=="lower_stop") l.payload_ratio=4;
        b.advance(430);
        if (n=="lower_stop") return near(b.height(),ride-.15,.0001);
        CHECK(near(b.height(),ride-.0545));
        if (n=="passive") return !s.air_trim && s.contacts==4;
        if (n=="install") l.air_suspension=true;
        else l.payload_ratio=0;
        b.advance(440);
        return near(b.height(),ride) && (n=="install" ? s.air_trim>.05 : !s.air_trim);
    }
    l.air_suspension=true;
    if (n=="airborne") {
        b.s=sim::spawn(b.v,b.road,{0,0,0,0,1.}).value();
        b.advance(16);
        return !s.contacts && !s.air_trim && s.vz<0;
    }
    if (n=="two_wheels") { s.contacts=2; b.advance(1); return !s.air_trim && s.contacts==4; }
    if (n=="driving") { b.advance(420,full); return s.x>1 && near(b.height(),ride,.00001); }
    b.advance(60);
    if (n=="rate") return near(s.air_trim,.02);
    if (n=="dip") return b.height()>.325 && b.height()<.36;
    if (n=="level") return !s.pitch && !s.roll && s.contacts==4;
    if (n=="balance") return s.wheels[0].compression==s.wheels[3].compression && s.wheels[2].compression>.12;
    if (n=="compression") return s.wheels[0].compression>s.air_trim && s.wheels[0].height==0;
    if (n=="copy") {
        auto other=b; b.advance(200,full); other.advance(200,full);
        return s.z==other.s.z && s.vz==other.s.vz && s.air_trim==other.s.air_trim && s.x==other.s.x;
    }
    if (n=="no_floor") {
        const auto missing=platform(-5.);
        CHECK(sim::step_trip(b.v,missing,{full},s,&l));
        const auto trim=s.air_trim;
        CHECK(sim::step_trip(b.v,missing,{full},s,&l));
        return !s.contacts && s.air_trim==trim;
    }
    b.advance(360);
    CHECK(near(b.height(),ride) && near(s.air_trim,.0545));
    if (n=="regulated") return std::abs(s.vz)<.00001;
    if (n=="added") { l.payload_ratio=1; b.advance(430); return near(b.height(),ride) && near(s.air_trim,.109); }
    if (n=="upper_stop") { l.payload_ratio=9; b.advance(620); return near(b.height(),ride) && s.air_trim==.15; }
    if (n=="removed") { l.air_suspension=false; b.advance(430); return !s.air_trim && near(b.height(),ride-.0545); }
    if (n=="rise" || n=="bleed" || n=="reset") {
        l.payload_ratio=0; b.advance(30);
        if (n=="rise") return b.height()>ride && s.contacts==4;
        if (n=="bleed") return near(s.air_trim,.0445);
        b.advance(360); return near(b.height(),ride) && !s.air_trim;
    }
    if (n=="bump" || n=="return" || n=="damper" || n=="trough" || n=="kerb" || n=="rolling") {
        const auto diff=n=="trough" ? -.06 : .06;
        b.road=platform(diff);
        b.advance(10,full);
        if (n=="kerb") return s.contacts==4 && s.wheels[0].height==diff;
        if (n=="damper") return s.vz>0 && s.vz<.6;
        if (n=="bump" || n=="trough") return diff*(b.height()-ride)>0 && near(s.air_trim,.0545);
        b.advance(170,full); CHECK(near(b.height(),ride+diff,.0001));
        if (n=="rolling") return s.drive.speed_m_s>0 && !s.tip.tipped();
        b.road=platform(); b.advance(240,full);
        return near(b.height(),ride,.0001) && near(s.air_trim,.0545);
    }
    return false;
}

bool gearbox(Name n) {
    auto v=service_stand::truck();
    auto s=sim::resume_drive(v,4,8.).value();
    sim::RoadLoad load;
    load.timed_automatic=true;
    auto tick=[&](DriverInput cmd=full,unsigned hz_=120){
        CHECK(sim::step_loaded(v,{1,hz_},cmd,load,s));
    };
    if (n=="hold") { s.speed_m_s=68; tick(); return s.gear==4 && !s.target; }
    if (n=="redline") { s.speed_m_s=91; tick(); return s.gear==4 && !s.target; }
    if (n=="legacy") { load.timed_automatic=false; tick(); return s.gear==2 && !s.target; }
    if (n=="manual") { tick({Selector::drive,1000,0,4}); return s.gear==4 && !s.target; }
    if (n=="reverse") { tick({Selector::reverse,1000}); return s.gear==1 && !s.target; }
    if (n=="stop") { s.speed_m_s=0; tick({Selector::neutral}); return s.gear==1 && !s.speed_m_s; }
    if (n=="wrong_way") { s.speed_m_s=-1; tick(); return s.gear==1 && s.speed_m_s<0; }
    if (n=="first") { s.gear=2; tick(); return !s.target && s.gear==2; }
    if (n=="launch") { s.gear=1; s.speed_m_s=0; tick(); return s.gear==2 && s.speed_m_s>0; }
    if (n=="single") { s.speed_m_s=27; tick(); tick(); return s.gear==3; }
    if (n=="reverse_shift") { s.speed_m_s=0; tick({Selector::reverse,850}); return !s.gear && s.speed_m_s<0; }
    if (n=="coast") { tick({Selector::drive}); return s.target==2 && s.speed_m_s<8; }
    if (n=="gain") {
        auto hold=s;
        tick(); tick();
        for (int i=0;i<2;++i) CHECK(sim::step_loaded(v,{},{Selector::drive,1000,0,4},load,hold));
        for (int i=0;i<8;++i) {
            tick(); CHECK(sim::step_loaded(v,{},{Selector::drive,1000,0,4},load,hold));
        }
        return s.speed_m_s>hold.speed_m_s && s.rpm!=hold.rpm;
    }
    auto rate=n=="fast" || n=="fast_wait" ? 240u : n=="slow" ? 60u : 120u;
    tick(full,rate);
    CHECK(s.gear==1 && s.automatic_from==4 && s.target==2);
    if (n=="request") return (s.events&shifted) && !s.shift_left && s.speed_m_s<8;
    if (n=="fast_wait") return s.shift_left==1;
    if (n=="cancel") { tick({}); return !s.target && s.gear==1; }
    if (n=="cutoff") { tick({Selector::drive,0,0,0,true}); return !s.target && !s.rpm && s.ignition_off; }
    if (n=="clutch") { tick({Selector::drive,1000,0,3}); return s.target==3 && s.shift_left==17 && s.gear==1; }
    if (n=="overrun") { s.speed_m_s=78; tick(); return !s.target && s.gear==4; }
    if (n=="redirect") { s.speed_m_s=27; tick(); return s.target==3 && s.gear==1 && s.automatic_from==4; }
    if (n=="manual_same") { tick({Selector::drive,1000,0,2}); return s.gear==1 && s.target==2 && s.shift_left==17; }
    if (n=="invalid") { return !sim::step_loaded(v,{},{Selector::drive,1001},load,s) && s.tick==1 && s.target==2; }
    tick(full,rate);
    if (rate==240) { CHECK(s.gear==1 && !s.shift_left); tick(full,rate); }
    CHECK(s.gear==2 && !s.target && !s.shift_left);
    if (n=="fast" || n=="slow" || n=="normal") return s.tick==rate/200+2;
    if (n=="skip") return s.events&shifted;
    if (n=="once") { tick(); return !(s.events&shifted); }
    if (n=="up" || n=="up_delay") {
        s.speed_m_s=30; tick();
        if (n=="up_delay") return s.target==3 && s.gear==1 && s.automatic_from==2;
        tick(); return !s.target && s.gear==3 && (s.events&shifted);
    }
    return false;
}

bool driver(Name n) {
    auto v=service_stand::truck();
    Shifter lever;
    auto keys=Keys::parse("UP,CTRL",{}).value();
    auto filter=KeyPedals::for_load(v,0,Keyboard::freight);
    auto down=[&](Keys k,double speed=8.,bool manual=false){
        return lever.couple(lever.pedals(filter,k,speed),manual);
    };
    auto plain=Keys::parse("UP",{}).value();
    if (n=="ctrl") return !down(Keys::parse("CTRL",{}).value()).pedals.throttle;
    if (n=="brake") return !down(Keys::parse("CTRL,UP,DOWN",{}).value()).pedals.throttle;
    if (n=="turn") return down(Keys::parse("CTRL,UP,LEFT",{}).value()).steer==1000;
    if (n=="latched") {
        CHECK(lever.press(Key::x,false,false,v,0));
        return down(keys,0).pedals.selector==Selector::reverse;
    }
    if (n=="engine") {
        CHECK(lever.press(Key::space,false,false,v,0));
        const auto p=down(keys).pedals;
        return p.ignition_off && !p.throttle;
    }
    if (n=="auto") return !lever.press(Key::z,false,false,v,8) && !down(keys).pedals.manual;
    if (n=="manual") {
        lever.reset(sim::resume_drive(v,4,8.).value());
        return down(keys,8,true).pedals.manual==4;
    }
    if (n=="rebind") {
        Bindings b;
        CHECK(b.assign(Action::gas,Key::q));
        return down(Keys::parse("Q,CTRL",b).value()).pedals.throttle==40;
    }
    if (n=="first") return down(keys).pedals.throttle==40;
    if (n=="up") return down(plain).pedals.throttle==12;
    if (n=="launch") {
        for (int i=0;i<24;++i) CHECK(!down(keys,0).pedals.throttle);
        return down(keys,0).pedals.throttle==510;
    }
    Bench b;
    b.s.drive=sim::resume_drive(v,4,8.).value();
    auto copy=b;
    TripTape tape;
    for (unsigned i=1;i<=72;++i) {
        const auto cmd=down(i>24 ? keys : plain);
        CHECK(tape.sample(cmd,false));
        b.advance(1,cmd.pedals);
        if (i==1 && n=="pending") return b.s.drive.target==2 && b.s.drive.gear==1 && b.s.drive.automatic_from==4;
        if (i==2 && n=="gear") return b.s.drive.gear==2 && !b.s.drive.target;
        if (i==24 && n=="ramp") return cmd.pedals.throttle==213;
        if (i==25 && n=="boost") return cmd.pedals.throttle==510;
        if (i==72 && n=="three_quarters") return cmd.pedals.throttle==750;
    }
    if (n=="ordinary") return down(plain).pedals.throttle==428;
    if (n=="release") return !down({}).pedals.throttle && down(keys).pedals.throttle==40;
    const auto held=HeldControls::capture(keys,filter,lever);
    const auto bytes=tape.save(11,12,{},0,held);
    const auto after=TripTape::read({bytes.data(),bytes.size()});
    CHECK(after);
    if (n=="persist") return after->controls().active() && after->ticks()==72;
    if (n=="tape") return after->runs().front().input.pedals.throttle==12 &&
                          after->runs().back().input.pedals.throttle==750;
    for (const auto& r:after->runs()) copy.advance(r.count,r.input.pedals);
    if (n=="restored") return b.s.drive.rpm==copy.s.drive.rpm && b.s.drive.gear==copy.s.drive.gear && b.s.x==copy.s.x;
    return false;
}

bool rig(Name n) {
    const auto t=train_stand::Rig{}.pair();
    Bench b;
    b.v=t.combined();
    b.s=sim::spawn(b.v,b.road,{0,0,0}).value();
    constexpr auto kg=5000;
    const auto axle=t.mass(kg);
    b.load.payload_ratio=axle.saddle/t.tractor().mass_kg;
    b.v.mass_kg+=kg;
    b.advance(420);
    CHECK(near(b.height(),ride-.109*b.load.payload_ratio,.0001));
    if (n=="pin") return axle.saddle>0 && axle.saddle<t.trailer().mass_kg+kg;
    if (n=="weight") return axle.total()==b.v.mass_kg && b.height()>ride-.109*kg/t.tractor().mass_kg;
    b.load.air_suspension=true;
    b.advance(450,full);
    CHECK(near(b.height(),ride,.0001));
    if (n=="motion") return b.s.drive.speed_m_s>0 && b.s.x>0 && b.s.contacts==4;
    if (n=="reserve") return near(b.s.air_trim,.109*axle.saddle/t.tractor().mass_kg);
    if (n=="empty") {
        b.load.payload_ratio=t.mass(0).saddle/t.tractor().mass_kg;
        b.v.mass_kg-=kg;
        b.advance(1);
        CHECK(b.s.vz>0 && b.s.air_trim>0);
        b.advance(420);
        return b.s.air_trim>0 && near(b.height(),ride,.0001);
    }
    if (n=="release") {
        b.v=t.tractor(); b.load.payload_ratio=0;
        b.advance(410); return !b.s.air_trim && near(b.height(),ride,.0001);
    }
    return false;
}

struct Job {
    Delivery d;
    Trip trip;
};
Job job(bool air) {
    auto v=service_stand::truck();
    Product product{"LOAD",0,Body::truck,5.,.25,100,.8,.75};
    Order o;
    o.from="0101"; o.to="0200";
    o.bill=Waybill{"LOAD",0,0,1000000000,40000000000ull,0,0,product};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{200,0,0},200000}};
    r.legs={{"road",200000,false}};
    r.pricing=FreightDistances{200,2500};
    r.receiver=ReceivingArea{{200,0,0},1,0,7.5,2,2,200};
    auto d=std::get<Delivery>(Delivery::create(o,r,v));
    CHECK(d.enable_race({},{}));
    auto kit=sim::Equipment::from_buttons(air ? button(Part::suspension) : 0u).value();
    CHECK(d.enable_fuel(1,kit));
    return {std::move(d),Trip::create(v,platform(),freight_trail(r)->start).value()};
}
bool world(Name n) {
    auto a=job(true),b=job(false);
    if (n=="before") {
        CHECK(a.d.step_world(a.trip,{full}));
        return !a.trip.state().drive.tick && !a.trip.state().air_trim;
    }
    for (auto* run:{&a,&b}) {
        CHECK(run->d.step_world(run->trip,{},DepotAction::load));
        CHECK(run->d.state().cargo>0);
        for (unsigned i=0;i<350;++i) CHECK(run->d.step_world(run->trip,{full}));
    }
    const auto& up=a.trip.state();
    const auto& down=b.trip.state();
    const auto ratio=double(a.d.state().cargo)/a.trip.vehicle().mass_kg;
    if (n=="automatic") return near(up.air_trim,.109*ratio) && !down.air_trim;
    if (n=="height") return near(up.z-down.z,.109*ratio,.0001) && up.z>down.z;
    if (n=="contacts") return up.contacts==4 && down.contacts==4 && !up.tip.tipped();
    if (n=="probes") return up.wheels[0].compression<down.wheels[0].compression;
    if (n=="clock") return a.d.state().tick==351 && a.d.state().tick==up.drive.tick;
    if (n=="motion") return up.x==down.x && up.x>0 && up.drive.speed_m_s==down.drive.speed_m_s;
    if (n=="fuel") return a.d.vehicle_use()->fuel()==b.d.vehicle_use()->fuel();
    if (n=="valuation") return a.d.fee()==b.d.fee() && a.d.balance_micro()==b.d.balance_micro();
    if (n=="dashboard") return dashboard(a.d).devices->installed==button(Part::suspension) && !dashboard(b.d).devices->installed;
    if (n=="reset") return a.trip.reset({0,0,0}) && !a.trip.state().air_trim;
    if (n=="replace") return a.trip.replace(platform().world) && near(a.trip.state().air_trim,.109*ratio);
    if (n=="lost" || n=="receipt") {
        // Equal speed, terrain and obstacle. Hit the wall through WorldStep.
        auto w=std::make_shared<RoadWindow>(*platform().world);
        w->cells[0].walls.push_back({{{24,-10,0},{24,10,0}}});
        for (auto* run:{&a,&b}) {
            CHECK(run->trip.replace(w));
            for (int i=0;i<700 && !run->trip.state().blocked_direction;++i)
                CHECK(run->d.step_world(run->trip,{full}));
            CHECK(run->trip.state().blocked_direction && !run->d.finished());
        }
        CHECK(a.d.state().tick==b.d.state().tick);
        if (n=="lost") return a.d.integrity()>b.d.integrity();
        return dashboard(a.d).order->estimate_micro>dashboard(b.d).order->estimate_micro;
    }
    return false;
}

TruckInfo example() {
    TruckInfo t;
    t.truck="TRACTOR";
    t.route="0101 > 0200"; t.cargo="FREIGHT";
    t.horsepower=250;
    auto& h=t.panel;
    h.cash_micro=40000000000LL;
    h.vehicle_price=22000;
    h.drive.gear=4;
    h.drive.rpm=2345;
    h.drive.speed_m_s=-20;
    h.service=ServicePanel{.5,50.,100.,.75,.6,1600.};
    h.devices.emplace().installed=button(Part::suspension);
    auto& o=h.order.emplace();
    o.left_ticks=1738*120;
    o.load={1712.6,45.672}; o.capacity=t.capacity={8000,53.73};
    o.estimate_micro=7612123400LL; o.maximum_micro=9885810000LL;
    return t;
}

bool text(Name n) {
    auto t=example();
    auto& h=t.panel;
    auto& o=*h.order;
    if (n=="min") return currency(INT64_MIN,false)=="-$9223372036854";
    if (n=="max") return currency(INT64_MAX,true)=="€9223372036854";
    if (n=="tiny") return currency(-999999,true)=="€0";
    if (n=="zero") return currency(0,false)=="$0";
    if (n=="debt") return currency(-1234567,false)=="-$1";
    if (n=="no_units") { h.service.reset(); h.devices.reset(); t.horsepower.reset(); h.vehicle_price.reset(); }
    if (n=="empty" || n=="paid") { h.order.reset(); t.paid=n=="paid"; t.settlement=-24000000; }
    else if (n=="zero_load") o.load={};
    else if (n=="round") o.load={1999.9,8.125};
    else if (n=="invalid") o.load={invalid,-10};
    else if (n=="saturate") o.load={9999,60.};
    else if (n=="unbounded") o.load={1.e15,1.e15};
    else if (n=="active") { h.drive.target=2; h.drive.shift_left=1; }
    else if (n=="wide") h.drive.rpm=1.e12;
    else if (n=="long") t.cargo="СВЕРХДЛИННЫЙГРУЗ";
    else if (n=="title") t.truck="0123456789012345678901ЯБВГД";
    else if (n=="reverse") h.drive.gear=0;
    else if (n=="neutral") h.drive.gear=1;
    else if (n=="standard") h.devices->installed=0;
    else if (n=="damage") { h.devices->engine_ppb=245000000; o.integrity=.876; }
    else if (n=="overflow") o.maximum_micro=o.estimate_micro=INT64_MAX;
    auto ru=truck_card(t,{});
    auto en=truck_card(t,{SpeedUnit::mph,true,true});
    const auto& r=ru.rows;
    const auto& e=en.rows;
    if (n=="power") return r[0].value=="250 Л.С.    ПЕРЕДАЧА 3" && e[0].value=="250 HP    GEAR 3";
    if (n=="reverse") return e[0].value=="250 HP    GEAR R";
    if (n=="neutral") return e[0].value=="250 HP    GEAR N";
    if (n=="active") return e[0].value=="250 HP    GEAR 3 > 1";
    if (n=="speed") return r[1].value=="72 КМ/Ч    23X100" && e[1].value=="45 MPH    23X100";
    if (n=="odometer") return r[2].value=="1.60 КМ" && e[2].value=="1.00 MI";
    if (n=="fuel") return e[3].value=="50.00 / 100.00 L" && r[3].fill==38u;
    if (n=="tyres") return r[4].value=="75% / 60%";
    if (n=="kit") return r[5].value=="100% / ПНЕВМО" && e[5].value=="100% / AIR";
    if (n=="standard") return e[5].value=="100% / STD";
    if (n=="damage") return e[5].value=="25% / AIR" && e[9].value=="88% / 28:58";
    if (n=="route") return r[6].value=="0101 > 0200  FREIGHT";
    if (n=="tons") return r[7].value=="1.71 / 8.00 Т" && e[7].value=="1.71 / 8.00 T";
    if (n=="volume") return r[8].value=="45.67 / 53.73 М3" && e[8].value=="45.67 / 53.73 M3";
    if (n=="bars") return e[7].fill==16u && r[8].fill==64u;
    if (n=="age") return e[9].value=="100% / 28:58";
    if (n=="price") return e[10].value=="€7612 / €9885" && r[10].value=="$7612 / $9885";
    if (n=="vehicle") return e[11].value=="€22000" && r[11].value=="$22000";
    if (n=="cash") return e[12].value=="€40000" && r[12].value=="$40000";
    if (n=="mixed") return truck_card(t,{SpeedUnit::kmh,true,false}).rows[12].value=="$40000" &&
                           truck_card(t,{SpeedUnit::mph,false,true}).rows[1].value=="45 МИЛЬ/Ч    23X100";
    if (n=="no_units") return e[0].value=="-    GEAR 3" && e[2].value=="-" && e[3].value=="-" &&
                              !e[3].fill && e[5].value=="-" && e[11].value=="-";
    if (n=="empty") return r[6].value=="БЕЗ ГРУЗА" && e[7].fill==0u && e[10].value=="-";
    if (n=="paid") return e[10].label=="SETTLED" && e[10].value=="-€24";
    if (n=="round") return e[7].value=="2.00 / 8.00 T" && e[8].value=="8.13 / 53.73 M3";
    if (n=="zero_load") return e[7].value=="0.00 / 8.00 T" && r[8].value=="0.00 / 53.73 М3";
    if (n=="invalid" || n=="unbounded") return r[7].value=="- / 8.00 Т" && e[8].value=="- / 53.73 M3";
    if (n=="saturate") return e[7].fill==76u && e[8].fill==76u;
    if (n=="long") return r[6].value=="0101 > 0200  СВЕРХДЛИННЫЙ." && r[7].fill==16u;
    if (n=="title") return ru.title=="F3 / 0123456789012345678901.";
    if (n=="wide") return e[1].value=="45 MPH    4294967295X100" && e[2].value=="1.00 MI";
    if (n=="overflow") return e[10].value=="-" && e[12].value=="€40000";
    if (n=="footer") return ru.footer=="ESC / ВЕРНУТЬСЯ НА ДОРОГУ" && en.footer=="ESC / RETURN TO ROAD";
    if (n=="unchanged") return h.drive.speed_m_s==-20 && h.cash_micro==40000000000LL && h.order->load.kg==1712.6;
    if (n=="panel") {
        Scene scene;
        auto id=append_card(scene,ru);
        auto& mesh=scene.meshes.at(id);
        CHECK(!mesh.vertices.empty());
        for (const auto& vertex:mesh.vertices)
            CHECK(vertex.position[0]>=0 && vertex.position[0]<=584 && vertex.position[1]>=0 && vertex.position[1]<=472);
        return true;
    }
    return false;
}
bool dial(Name n) {
    Scene scene;
    bool miles=n=="mph";
    auto rig=append_truck(scene,.5f,true,{miles ? SpeedUnit::mph : SpeedUnit::kmh,false,false});
    TripState s{};
    s.drive.speed_m_s=n=="zero" ? 0. : n=="three" ? -30. : n=="truncate" ? 4.999 : -20.;
    if (n=="ten") s.drive.gear=11;
    if (n=="last") s.drive.gear=14;
    const auto frame=follow(scene,rig,s,s,1.,1.5f,false);
    if (n=="ten" || n=="last")
        return std::count_if(frame.frame.commands.begin(),frame.frame.commands.end(),[&](const auto& c) {
            return c.mesh>=rig.gears && c.mesh<rig.region && c.mesh-rig.gears==s.drive.gear;
        })==1;
    std::string digits;
    for (const auto& c:frame.frame.commands)
        if (c.mesh>=rig.digits && c.mesh<rig.gears) digits+=char('0'+(c.mesh-rig.digits)%10);
    if (n=="mph") return digits=="45";
    if (n=="kmh") return digits=="72";
    if (n=="zero") return digits=="0";
    if (n=="three") return digits=="108";
    if (n=="truncate") return digits=="17";
    return false;
}

// One catalogue read covers every powered chassis, all actual pin pairs
// and all recorded keyboard durations. No rendering, OS clock or final
// delivery inputs in the drive bench.
int scan(const char* root,const char* file) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto rigs=std::get<std::vector<WheelRig>>(assets::wheel_rigs(dir,c));
    const auto road=platform();
    for (const auto& v:c.vehicles) {
        if (!sim::initial_drive(v,{},0)) continue;
        std::cout << "cab " << v.slot;
        for (auto speed:{1.,5.,10.,15.,20.,30.,50.,75.}) {
            auto s=sim::spawn(v,road,{0,0,0}).value();
            s.drive=sim::resume_drive(v,v.num_gear_raw,speed).value();
            sim::RoadLoad l;
            for (int i=0;i<2;++i) CHECK(sim::step_trip(v,road,{full},s,&l));
            CHECK(s.drive.gear>=2 && s.drive.gear<=v.num_gear_raw);
            std::cout << " " << s.drive.gear-1;
        }
        std::cout << "\n";
        for (const auto& trailer:c.vehicles) {
            auto t=sim::Train::make(v,trailer,rigs.at(v.slot),rigs.at(trailer.slot));
            if (!t) continue;
            CHECK(t->park(t->aligned({})));
            const auto code=t->connect(1,{});
            if (code!=sim::HitchResult::connected) {
                CHECK(code==sim::HitchResult::height);
                std::cout << "rejected " << v.slot << " " << trailer.slot << "\n";
                continue;
            }
            const auto payload=t->combined().capacity.kg;
            auto axle=t->mass(payload);
            auto combination=t->combined();
            combination.mass_kg+=static_cast<float>(payload);
            sim::RoadLoad l;
            l.payload_ratio=axle.saddle/v.mass_kg;
            auto s=sim::spawn(combination,road,{0,0,0}).value();
            const auto mm=[&]{return std::llround(1000*(s.z-combination.wheel_radius_m));};
            for (int i=0;i<360;++i) CHECK(sim::step_trip(combination,road,{},s,&l));
            std::cout << "pin " << v.slot << " " << trailer.slot << " " << mm();
            l.air_suspension=true;
            for (int i=0;i<640;++i) CHECK(sim::step_trip(combination,road,{full},s,&l));
            CHECK(s.contacts==4 && s.x>0);
            std::cout << " " << mm() << " " << std::llround(1000*s.air_trim) << "\n";
        }
    }
    const auto& v=c.vehicles.at(21);
    const auto bytes=adapters::read_file(std::filesystem::u8path(file),formats::grip_size);
    const auto grip=std::get<Grip>(assets::grip_table(file,{bytes.data(),bytes.size()}));
    unsigned ctrl=0,idle=0,gas=0,coast=0,brake=0;
    while (std::cin>>ctrl>>idle>>gas>>coast>>brake) {
        CHECK(ctrl<=1 && idle<=240 && gas<=600 && coast<=240 && brake<=600);
        for (const bool tyres:{false,true}) {
            sim::RunningGear running;
            if (tyres) CHECK(running.prepare_world(rigs.at(v.slot),grip,false));
            auto s=sim::spawn(v,road,{0,0,0}).value();
            auto k=KeyPedals::for_load(v,0,Keyboard::freight);
            unsigned peak=0,last=1;
            sim::RoadLoad l;
            std::cout << (tyres ? "tyres" : "run");
            for (unsigned tick=0;tick<idle+gas+coast+brake+60;++tick) {
                const auto command=tick<idle ? DriveKey::release : tick<idle+gas ? (ctrl ? DriveKey::kickdown : DriveKey::up) :
                    tick>=idle+gas+coast && tick<idle+gas+coast+brake ? DriveKey::down : DriveKey::release;
                const auto input=k.step(command,s.drive.speed_m_s);
                if (tyres) {
                    running.sample_world({s.x,s.y,0},0,*road.world,s.region);
                    l.running=&running;
                }
                CHECK(sim::step_trip(v,road,{input},s,&l));
                const auto reading=instruments(s.drive);
                peak=std::max(peak,reading.speed);
                if (s.drive.gear!=last) {
                    last=s.drive.gear;
                    std::cout << " " << tick+1 << " " << last << " " << reading.speed;
                }
            }
            std::cout << " " << peak << " " << instruments(s.drive).speed << "\n";
        }
    }
    return 0;
}
bool history(Name n) {
    sim::DriveHistory h;
    if (n=="cold_revs") return h.revs(56)==56;
    if (n=="cold_force") return h.pull(175.,1)==175.;
    h.record(26.,500.,1);
    if (n=="neutral") return !h.pull(0.,0);
    if (n=="same") return h.pull(0.,1)>200;
    if (n=="reverse") return h.pull(13.,-1)==13.;
    if (n=="zero") return h.count==1 && h.cursor==1 && h.direction==1;
    if (n=="shaft") return h.revs(0.)>12 && h.revs(0.)<13.;
    if (n=="sign") { h.record(0.,10.,-1); return h.pull(10.,-1)<=10. && h.direction==-1; }
    if (n=="idle") { h.record(0.,0.,0); return !h.pull(0.,1) && h.direction==0; }
    if (n=="half" || n=="fade" || n=="cosine" || n=="window") {
        for (int i=1;i<30;++i) h.record(0.,0.,1);
        double total=0.;
        for (int i=0;i<=30;++i) total+=1.-i*i/3600.;
        if (n=="half") return near(h.pull(0.,1),375./total);
        for (int i=30;i<60;++i) h.record(0.,0.,1);
        if (n=="fade") return !h.pull(0.,1) && h.revs(0.)>0;
        for (int i=60;i<83;++i) h.record(0.,0.,1);
        if (n=="cosine") return h.revs(0.)>0 && h.revs(0.)<.001;
        h.record(0.,0.,1);
        return !h.revs(0.);
    }
    for (int i=1;i<420;++i) h.record(26.,500.,1);
    if (n=="steady") return near(h.pull(500.,1),500.) && near(h.revs(26.),26.);
    if (n=="count") return h.count==84;
    if (n=="wrap") return !h.cursor && h.count==84;
    if (n=="restore") {
        auto other=h;
        other.record(18.,100.,1); h.record(18.,100.,1);
        return other.revs(0.)==h.revs(0.) && other.pull(100.,1)==h.pull(100.,1);
    }
    if (n=="burst") { h.record(26.,800.,1); return h.pull(500.,1)>500. && h.pull(500.,1)<510.; }
    if (n=="direction") { h.record(20.,0.,0); return !h.pull(0.,-1) && !h.pull(0.,1); }
    if (n=="reengage") { h.record(12.,0.,0); return h.pull(1000.,1)>24. && h.pull(1000.,1)<26.; }
    return false;
}

bool response(Name n) {
    auto x=job(true);
    auto& d=x.d;
    auto& t=x.trip;
    WheelRig rig;
    rig.count=rig.supports=4; rig.empty_kg=t.vehicle().mass_kg;
    for (unsigned i=0;i<4;++i)
        rig.mounts[i]={wheel_y(i),wheel_x(i),0.,.5,.3,true,i<2,true};
    Grip table;
    for (auto& row:table.limit) row.fill(.8f);
    table.longitudinal.fill(.05f); table.transverse.fill(.1f);
    CHECK(d.enable_world_wheels(rig,table) && d.step_world(t,{},DepotAction::load));
    auto tick=[&](DriverInput key){CHECK(d.step_world(t,{key}));};
    const auto& h=d.wheels()->history();
    if (n=="start") return !h.count && !t.state().air_trim;
    for (unsigned i=0;i<70;++i) tick({});
    if (n=="wait") return h.count==70 && !h.direction && t.state().air_trim>0;
    const auto initial=d.vehicle_use()->used_l();
    tick(full);
    const auto& drive=t.state().drive;
    const auto shaft=sim::tachometer(d.loaded(),drive,full);
    if (n=="rpm") return drive.rpm>0 && drive.rpm<shaft && dashboard(d).drive.rpm==drive.rpm;
    if (n=="fuel") return near(d.vehicle_use()->used_l()-initial,shaft/1800./800/120*100.,1.e-10);
    if (n=="contact") return d.wheels()->frame().support==15 && !d.wheels()->frame().missing;
    if (n=="start_force") return h.direction==1 && h.axle[10]>0 && d.wheels()->frame().acceleration>0;
    if (n=="skip") {
        CHECK(!d.step_world(t,{{Selector::drive,1001}}));
        return h.count==71 && h.cursor==71;
    }
    for (unsigned i=0;i<50;++i) tick(full);
    if (n=="cutoff") { tick({Selector::drive,0,0,0,true}); return !drive.rpm && !h.count && !h.direction; }
    if (n=="restart") {
        tick({Selector::drive,0,0,0,true}); tick(full);
        return drive.rpm>0 && h.count==1 && h.cursor==1;
    }
    if (n=="neutral") { tick({}); return !h.direction && !h.pull(0.,1); }
    if (n=="braking") {
        const auto before=drive.speed_m_s;
        tick({Selector::drive,0,1000});
        return before>0 && drive.speed_m_s<before && d.wheels()->frame().acceleration<0;
    }
    if (n=="reset") { auto next=job(true); return !next.d.wheels() && !next.trip.state().air_trim; }
    if (n=="room") {
        const auto last=h.cursor;
        CHECK(t.replace(platform().world));
        tick(full);
        return h.cursor==last+1 && h.count==84;
    }
    if (n=="same") return drive.speed_m_s==d.state().drive.speed_m_s && drive.rpm==d.state().drive.rpm;
    if (n=="driving") return t.state().x>0 && drive.gear>1 && t.state().contacts==4;
    return false;
}

bool run(Name key) {
    const auto at=key.find('.');
    if (at==Name::npos) return false;
    const auto group=key.substr(0,at),test=key.substr(at+1);
    if (group=="response") return response(test);
    if (group=="history") return history(test);
    if (group=="spring") return pressure(test);
    if (group=="automatic") return gearbox(test);
    if (group=="driver") return driver(test);
    if (group=="saddle") return rig(test);
    if (group=="world") return world(test);
    if (group=="f3") return text(test);
    if (group=="dial") return dial(test);
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==4 && Name(argv[1])=="--scan") return scan(argv[2],argv[3]);
    return atomic_main(argc,argv,run);
}
