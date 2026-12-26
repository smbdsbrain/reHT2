#include "firm_stand.hpp"
#include <reht2/presentation/pager.hpp>
#include <reht2/session/keys.hpp>
#include <reht2/session/trip_tape.hpp>
#include <reht2/session/career_tape.hpp>
#include "patrol_world.hpp"
#include <reht2/sim/roam.hpp>
#include <reht2/sim/trip.hpp>

namespace {
using namespace firm_stand;
namespace pw=patrol_world;
using A=AirPatrol::Phase;
using T=Intervention::Threat;
constexpr auto stop=DepotAction::none;

bool fly(Name n) {
    AirPatrol a;
    RoadUser u{{10.,0.,4.,0.},12.};
    PatrolLog log;
    auto step=[&](unsigned tick,bool hidden=false) { a.step(tick,log,&u,hidden); };
    if (n=="clear") { step(1); return !a.flying(); }
    log.report();
    if (n=="stationary") { u.speed=0; step(1); return !a.flying(); }
    if (n=="inside") { step(1,true); return !a.sorties; }
    if (n=="absent") { a.step(1,log,nullptr,false); return !a.sorties; }
    if (n=="reverse") { u.speed=-5; step(1); return a.flying(); }
    step(1);
    const auto at=1+hz;
    if (n=="launch") return a.sorties==1 && a.phase==A::climb && a.cab.z>u.cab.z;
    if (n=="climb") { const auto z=a.cab.z; step(hz); return !a.sight && a.cab.z>z; }
    if (n=="far") { u.cab.y=140; step(at); return a.phase==A::follow && !a.sight; }
    if (n=="range") { u.cab.y=600; step(at); return a.phase==A::depart; }
    if (n=="lost") { a.step(3,log,nullptr,false); return a.phase==A::depart; }
    if (n=="facing") { step(at); return a.cab.yaw>0 && a.speed<=60.; }
    if (n=="pace") { u.cab.x=290; step(at); return a.speed==60.; }
    step(at);
    CHECK(a.sight && a.phase==A::hover);
    if (n=="contact") return a.warnings==1 && a.contact==at;
    if (n=="hold") { step(at+1); return a.contact==at && a.warnings==1; }
    if (n=="limit") { step(a.launched+AirPatrol::timeout); return !a.departures; }
    if (n=="timeout") { step(a.launched+AirPatrol::timeout+1); return a.departures==1; }
    if (n=="tunnel") { step(at+10,true); return !a.sight && a.hidden==1 && a.phase==A::follow; }
    if (n=="emerge") {
        step(at+10,true); step(at+AirPatrol::attack);
        return a.sight && a.phase==A::hover && a.warnings==2;
    }
    const auto deadline=at+AirPatrol::attack;
    step(deadline-1);
    if (n=="before") return a.phase==A::hover && !a.intercepts;
    if (n=="obey") { u.speed=.5; step(deadline); return !a.intercepts; }
    step(deadline);
    CHECK(a.phase==A::intercept);
    if (n=="fire") return a.intercepts==1;
    if (n=="follow") { u.cab.x=300; step(deadline+1); return !a.sight && a.phase==A::follow; }
    if (n=="once") { step(deadline+1); return a.intercepts==1; }
    if (n=="shelter") { step(deadline+1,true); return !a.sight && a.phase==A::follow; }
    log.warning=0;
    step(deadline+1);
    if (n=="release") return a.phase==A::depart && !a.sight;
    const auto z=a.cab.z;
    step(deadline+5*hz);
    if (n=="leave") return a.flying() && a.cab.z>z;
    step(deadline+5*hz+1);
    if (n=="ground") return !a.flying() && !a.speed && a.departures==1;
    if (n=="retry") { log.warning=2; step(deadline+6*hz); return a.sorties==1; }
    if (n=="new") { log.report(); step(deadline+6*hz); return a.sorties==2; }
    return false;
}

bool patrol(Name n) {
    pw::World w;
    CHECK(w.add({{0,0,55.,0.,90}}));
    w.player.cab={10.,0.,0.,0.}; w.player.speed=30;
    auto& p=w.flow.pursuit();
    const auto& l=w.flow.law();
    if (n=="paint") { w.flow.paint(true); w.run(1); return !p.air.flying(); }
    if (n=="limit") { w.player.speed=25.; w.run(1); return !p.air.flying(); }
    if (n=="below") { w.flow.shelter(true); w.run(1); return !p.air.flying() && l.pending().speed; }
    w.run(1);
    const auto& log=w.flow.patrols();
    if (n=="siren") return log.detected==1 && w.cars[0].priority() && p.air.sorties==1;
    if (n=="pass") { w.player.cab.x=165.; w.run(1); return p.air.flying() && !w.cars[0].priority(); }
    w.tick=hz; w.run(1);
    CHECK(p.air.sight);
    if (n=="one") return log.calls==1 && p.air.warnings==1 && l.pending().amount()==500*money;
    if (n=="ceiling") { w.flow.shelter(true); w.run(1); return p.air.hidden==1 && !p.air.sight; }
    w.tick+=AirPatrol::warning-2; w.run(1);
    if (n=="first") return log.warning==2;
    w.run(1);
    if (n=="repeat") return log.warning==3 && log.repeats==1;
    w.tick+=AirPatrol::attack-AirPatrol::warning-1;
    w.player.cab.x=48.;
    w.run(1);
    if (n=="intercept") return p.air.intercepts==1 && p.fired==1 && p.shot.gun==Gun::aircraft;
    if (n=="lost") { w.run(1,false); return !log.warning && !p.air.sight && p.shot.gun==Gun::none; }
    if (n=="handback") {
        w.flow.clear_violation(); w.run(1);
        return p.air.departures==1 && !log.complied;
    }
    w.player.speed=0;
    w.run(1);
    if (n=="collect") return log.complied==1 && !log.warning && l.spent()==500*money && !l.pending().amount();
    w.run(1);
    if (n=="depart") return p.air.phase==A::depart && !p.air.sight;
    return n=="paid" && l.payments()==1 && log.complied==1;
}

struct Encounter {
    Pursuit p;
    PatrolLog log;
    Intervention street;
    RoadUser user{{},12.};
    std::vector<RoadCar> cars{1};
    Fences walls;
    Encounter() {
        auto& car=cars.front();
        car.cab={10.,1.5,0.,0.};
        car.speed=10.; car.exit=70; car.revision=7; car.gang=true;
        street.follow(1,7,10.,12.,8000.);
        street.follow(601,7,10.,12.,8000.);
    }
    void run(unsigned now=601) { p.step(now,log,street,&user,cars,&walls); }
    void cop() {
        auto& car=cars[0];
        car.gang=false; car.local=true; car.patrol=Patrol{};
        car.patrol->response.priority=true;
        log.warning=4;
    }
};

bool fire(Name n) {
    Encounter w;
    auto& c=w.cars[0];
    auto& p=w.p;
    auto& s=w.street;
    if (n=="absent") { p.step(610,w.log,s,nullptr,w.cars,nullptr); return !p.fired; }
    if (n=="truce") s.truce_until=602;
    if (n=="shield") {
        // A vehicle can have the same number as an unrelated aerial alert.
        Encounter air;
        auto& heli=air.p.air;
        heli.cab={10.,0.,12.,0.}; heli.sight=true; heli.phase=A::intercept;
        heli.alert=air.log.alerts=air.cars[0].revision;
        air.log.warning=4;
        air.cars[0].gang=false;
        air.cars[0].cab={5.,0.,6.,0.};
        air.run();
        CHECK(air.p.blocked==1 && air.p.shot.gun==Gun::aircraft);
        CHECK(air.p.under_fire(601,air.log,air.street)==Gun::aircraft);
    }
    if (n=="escort") s.escorted_until=605;
    if (n=="released") s.release();
    if (n=="demand") s.threat=T::demand;
    if (n=="civilian") c.gang=false;
    if (n=="other") ++c.revision;
    if (n=="departed") c.station=c.exit;
    if (n=="crash") c.recovery.phase=RoadRecovery::Phase::braking;
    if (n=="bridge") c.cab.z=3.01;
    if (n=="far") c.cab.x=31.;
    if (n=="edge") c.cab={30.,0.,0.,0.};
    if (n=="slow") w.user.speed=.999;
    if (n=="left") c.cab.y=2.;
    if (n=="right") c.cab.y=-2.;
    if (n=="behind") c.cab.x=-10.;
    if (n=="backing") w.user.speed=-10.;
    if (n=="police" || n=="disabled" || n=="off" || n=="warning" || n=="distant") {
        w.cop();
        if (n=="warning") w.log.warning=3;
        if (n=="disabled") c.patrol->condition=.3;
        if (n=="off") c.patrol->response.priority=false;
        if (n=="distant") c.local=false;
    }
    if (n=="wall" || n=="over") {
        const double z=n=="wall" ? 0. : 3.;
        CHECK(w.walls.build({{{5.,-4.,z},{5.,5.,z}}}));
    }
    if (n=="shield" || n=="clear" || n=="nearest") {
        auto b=c; ++b.revision; b.gang=false;
        b.cab={5.,n=="clear" ? 4. : 1.,0.,0.};
        if (n=="nearest") { b.patrol=Patrol{}; b.local=true; b.patrol->response.priority=true; w.log.warning=4; }
        w.cars.push_back(b);
    }
    w.run();
    const auto& shot=p.shot;
    if (n=="left") return shot.hit && shot.left>0;
    if (n=="right") return shot.hit && shot.left<0;
    if (n=="behind") return shot.hit && shot.forward<0;
    if (n=="backing") return shot.hit;
    if (n=="police") return shot.gun==Gun::police;
    if (n=="nearest") {
        CHECK(shot.gun==Gun::police && shot.source==8 && s.challenger);
        w.run(602);
        CHECK(p.under_fire(602,w.log,s)==Gun::police);
        w.log.warning=0;
        return p.under_fire(602,w.log,s)==Gun::none;
    }
    if (n=="wall" || n=="shield") return p.blocked==1 && !shot.hit && p.fired==1 && p.random==1;
    if (n=="clear" || n=="over") return !p.blocked && p.hits==1;
    if (n=="hit") return p.hits==1 && shot.hit && shot.gun==Gun::gang && shot.power==.3;
    if (n=="cooldown") { w.run(636); return p.fired==1 && shot.gun==Gun::none; }
    if (n=="interval") { w.run(637); return p.fired==2; }
    if (n=="deterministic") {
        auto same=p; w.run(637); same.step(637,w.log,s,&w.user,w.cars,&w.walls);
        return same.fired==2 && same.random==p.random && same.shot.roll==shot.roll;
    }
    if (n=="cease") {
        CHECK(p.under_fire(600+hz,w.log,s)==Gun::gang && p.under_fire(601+hz,w.log,s)==Gun::none);
        s.release(); w.log.warning=2; w.run(640);
        return p.fired==1 && shot.gun==Gun::none && p.under_fire(640,w.log,s)==Gun::none;
    }
    if (n=="surrender") {
        s.follow(604,7,8.,0.,8000.); w.run(638); return p.fired==1 && s.robberies==1 && !shot.hit;
    }
    constexpr Name quiet[]={"truce","escort","released","demand","civilian","other","departed",
        "crash","bridge","far","edge","slow","disabled","off","warning","distant"};
    return std::find(std::begin(quiet),std::end(quiet),n)!=std::end(quiet) && !p.fired;
}

bool block(Name n) {
    Encounter w;
    auto& c=w.cars[0];
    auto next=c.cab;
    if (n=="right") next.y=-1.;
    if (n=="behind") next.x=-1.;
    if (n=="opposite") next.yaw=3.14159265359;
    if (n=="far") next.x=26.;
    if (n=="side") next.y=7.;
    if (n=="above") next.z=3.1;
    if (n=="free") c.gang=false;
    if (n=="other") ++c.revision;
    if (n=="pass") c.pass.phase=PassPhase::moving_left;
    if (n=="queue") c.queue.starts=10;
    if (n=="recover") c.recovery.phase=RoadRecovery::Phase::braking;
    if (n=="wall") CHECK(w.walls.build({{{10.,0.,0.},{10.,2.,0.}}}));
    if (n=="early") w.street.threat=T::demand;
    w.p.steer(c,w.street,&w.user,next,n=="still" ? 0. : 12.,&w.walls);
    if (n=="right") return next.y> -1. && c.cut>0;
    if (n=="turn") return next.y<1.5 && c.cut<0 && next.yaw<0 && w.p.cut_ins==1;
    if (n=="slow") return std::abs(c.cut)<=2./hz && c.cut==c.offset();
    if (n=="limit") {
        for (int i=0;i<120;++i) {
            next={10.,4.,0.,0.};
            w.p.steer(c,w.street,&w.user,next,12.,nullptr);
        }
        return c.cut== -1.8 && w.p.cut_ins==1;
    }
    if (n=="resume") {
        w.street.release(); next=c.cab; w.p.steer(c,w.street,&w.user,next,12.,nullptr);
        return !c.cut && next.y==c.cab.y;
    }
    constexpr Name zero[]={"behind","opposite","far","side","above","free","other","pass","queue","recover","wall","early","still"};
    return std::find(std::begin(zero),std::end(zero),n)!=std::end(zero) && !c.cut && !w.p.cut_ins;
}

bool glass(Name n) {
    auto spec=service_stand::truck();
    auto plain=VehicleUse::create(spec).value();
    Equipment e;
    e.extras=button(Part::glass);
    auto safe=VehicleUse::create(spec,1.,e).value();
    auto wear=[](const auto& u) { return u.condition().damage_ppb[VehicleUse::cab_job]; };
    if (n=="invalid") return !plain.bullet(NAN,0) && !plain.bullet(-1,0) && !plain.bullet(1.,32768) && !wear(plain);
    if (n=="zero") return !plain.bullet(0.,0) && !wear(plain);
    if (n=="hot") return plain.bullet(1.,32200) && plain.burning() && !safe.bullet(1.,32200) && !safe.burning();
    if (n=="rare") return safe.bullet(1.,32767) && !safe.bullet(1.,32767);
    CHECK(!plain.bullet(.3,0) && !safe.bullet(.3,0));
    if (n=="wear") return wear(plain)==15000000;
    if (n=="plate") return wear(plain)==5*wear(safe);
    if (n=="engine") return plain.engine()==1. && plain.fuel()==1.;
    if (n=="again") { plain.bullet(.3,0); return wear(plain)==30000000; }
    if (n=="cap") { for (int i=0;i<80;++i) plain.bullet(1.,1); return wear(plain)==1000000000; }
    if (n=="repair") return plain.repair(Help::emergency,capital) && !wear(plain);
    if (n=="restore") return wear(VehicleUse::resume(spec,safe.condition()).value())==wear(safe);
    auto state=plain.condition();
    state.fire=Fire::burning; state.fire_ticks=5*hz;
    state.equipment.extras=button(Part::suppression);
    state.charges_used=3;
    auto last=VehicleUse::resume(spec,state).value();
    last.fire_tick();
    return n=="suppress" && !last.burning() && !last.charges() && wear(last)==wear(plain);
}

Delivery start(bool hidden=false,Money opening=capital) {
    const auto spec=service_stand::truck();
    auto p=item;
    p.unit_value=50000;
    if (hidden) {
        p.key="SECRET"; p.id=1; p.declared=item.key; p.illegal=true;
        p.illicit_factor=1.3;
    }
    Order o;
    o.from="0101"; o.to="0200"; o.seed=1024;
    o.bill=Waybill{p.label(),spec.slot,0,1000000000,static_cast<std::uint64_t>(opening),0,0,p};
    auto d=std::get<Delivery>(Delivery::create(o,pw::road(),spec));
    CHECK(d.enable_race({},{}));
    return d;
}
int count(const Delivery& d,Name event) {
    return static_cast<int>(std::count_if(d.events().begin(),d.events().end(),[&](const auto& e){ return e.name==event; }));
}

bool seize(Name n) {
    const bool car=n=="same" || n=="legal" || n=="car" || n=="mixed";
    const bool hidden=n=="mixed" || !car;
    auto d=start(hidden);
    const std::vector<Variant> fleet{pw::variant(false),pw::variant()};
    CHECK(d.enable_traffic({pw::car()},fleet,1,pw::network()));
    CHECK(d.enable_patrols({pw::car()},fleet,{{0,0,n=="far" ? 51. : 24.,0.,120}}));
    if (car) {
        Variant v;
        v.price=24375; v.slot=d.loaded().slot;
        CHECK(d.wanted_car(v));
    }
    d.step(DepotAction::load); d.step(stop);
    const auto& flow=*d.race()->stream();
    const auto& law=flow.law();
    if (n=="far") return d.state().cargo && !flow.street().checks && law.payments()==0;
    CHECK(law.payments()==1 && count(d,"police_fine")==1);
    if (n=="same") return law.spent()==19500*money && d.balance_micro()==capital-law.spent() && !count(d,"seized");
    if (n=="legal") return d.state().cargo && !d.finished() && !count(d,"robbed");
    if (n=="car") return !flow.wanted() && law.receipt().stolen && !law.receipt().illicit;
    if (n=="mixed") return law.spent()==39000*money && !d.state().cargo && count(d,"seized")==1;
    if (n=="amount") return law.spent()==19500*money && !d.transaction_micro() && d.balance_micro()==capital-law.spent();
    if (n=="cargo") return d.finished() && !d.state().cargo && !d.success();
    if (n=="street") return presentation::cargo_notice("robbed")=="ATTACKED_BY_MAFIA" &&
        presentation::cargo_notice("police_fine").empty() && !d.stolen_micro() && !flow.street().robberies && !count(d,"robbed");
    if (n=="order") {
        presentation::Pager pager;
        for (const auto& event:d.events()) {
            const auto code=presentation::cargo_notice(event.name);
            if (!code.empty()) CHECK(pager.post(std::string(code),"test",presentation::Urgency::hazard));
        }
        pager.present();
        return pager.current() && pager.current()->key=="LOAD_SEIZED" && pager.signals()==1 &&
            d.events().back().name=="seized" && d.events().at(d.events().size()-2).name=="police_fine";
    }
    if (n=="once") { d.step(stop); return count(d,"seized")==1 && law.payments()==1; }
    if (n=="none") return !flow.pursuit().air.sorties && !flow.pursuit().fired;
    return n=="reason" && law.receipt().message()==9 && !law.receipt().stolen;
}

bool loss(Name n) {
    const auto spec=service_stand::truck();
    auto u=VehicleUse::create(spec).value();
    CHECK(u.bullet(1.,32767));
    auto c=u.condition();
    c.fire_ticks=60*hz; c.engine_ppb=1;
    if (n=="last") {
        --c.fire_ticks;
        auto last=VehicleUse::resume(spec,c).value();
        last.fire_tick();
        return last.burning() && !last.burnt();
    }
    if (n=="restore") {
        c.fire=Fire::burnt; c.fire_ticks=0; c.engine_ppb=900000000;
        auto d=start(); CHECK(d.resume_fuel(c));
        return d.state().drive.ignition_off && !d.vehicle_use()->engine() && !d.vehicle_use()->load(0).engine;
    }
    const bool poor=n=="poor" || n=="denied";
    auto d=start(false,poor ? 10*money : capital);
    CHECK(d.resume_fuel(c));
    d.step(DepotAction::load);
    d.step(stop,DriveKey::up);
    const auto& v=*d.vehicle_use();
    const auto& s=d.state();
    CHECK(v.burnt());
    if (n=="burnt") return !v.engine() && !v.load(0).engine;
    if (n=="event") return count(d,"burnt")==1 && !d.finished();
    if (n=="rpm") return s.drive.ignition_off && !s.drive.rpm;
    if (n=="cargo") return s.cargo && d.integrity()==1. && !d.transaction_micro();
    if (n=="save") return VehicleUse::resume(spec,v.condition())->burnt() && v.condition().valid();
    const auto fuel=v.fuel();
    d.step(stop,DriveKey::kickdown);
    if (n=="off") return s.drive.ignition_off && !s.drive.rpm && s.drive.gear==1;
    if (n=="fuel") return v.fuel()==fuel;
    if (n=="once") return count(d,"burnt")==1 && !d.ignite();
    if (n=="exact") { auto copy=v; return !copy.repair(Help::emergency,v.quote(Help::emergency)->price_micro); }
    CHECK(d.rescue() && d.calls().size()==1);
    const auto& call=d.calls()[0];
    if (n=="poor") return !call.paid_micro && v.burnt() && d.balance_micro()==10*money;
    if (n=="denied") { d.step(stop,DriveKey::up); return !s.drive.rpm && count(d,"rescue_funds")==1; }
    if (n=="paid") return call.paid_micro>0 && call.quote_micro==call.paid_micro && d.balance_micro()==capital-call.paid_micro;
    if (n=="repair") return !v.burnt() && v.engine()==1. && !v.condition().damage_ppb[VehicleUse::cab_job];
    if (n=="repeat") return !d.rescue();
    d.step(stop,DriveKey::up);
    return n=="resume" && !s.drive.ignition_off && s.drive.rpm>0 && s.cargo;
}

Passage terrain() {
    RoadCell cell; cell.id=1; cell.name="road";
    cell.levels={0}; cell.level_material={1};
    auto window=std::make_shared<RoadWindow>(); window->cells.push_back(cell);
    Passage p; p.world=window;
    return p;
}

bool roll(Name n) {
    const auto spec=service_stand::truck();
    const auto road=terrain();
    auto t=spawn(spec,road,{0,0,0,0}).value();
    Strike hit{14.,0.,1.};
    if (n=="flat") return !overturn(t,Body::truck,0.) && !t.tip.angle;
    if (n=="bank") { t.roll=.001; return !overturn(t,Body::truck,0.) && !t.tip.tipped(); }
    if (n=="air") { t.contacts=0; return !overturn(t,Body::truck,70.) && !t.tip.rate; }
    if (n=="invalid") return !overturn(t,Body::truck,NAN) && !t.tip.rate;
    if (n=="front") { hit.left=0; hit.speed=40.; return !overturn(t,Body::truck,0.,&hit); }
    if (n=="light") { hit.speed=1.99; return !overturn(t,Body::truck,0.,&hit) && !t.tip.rate; }
    if (n=="return") {
        hit.speed=5.; CHECK(!overturn(t,Body::truck,0.,&hit));
        for (int i=0;i<70;++i) CHECK(!overturn(t,Body::truck,0.));
        return !t.tip.tipped() && !t.tip.angle && !t.tip.rate;
    }
    if (n=="car") return !overturn(t,Body::car,11.) && !t.tip.rate;
    if (n=="corner") {
        for (int i=0;i<120;++i) if (overturn(t,Body::truck,14.)) return t.tip.tipped() && !t.tip.roof();
        return false;
    }
    if (n=="right") hit.left=-1.;
    if (n=="roof" || n=="roof_stop") hit.speed=26.;
    t.drive.speed_m_s=n=="reverse" ? -3. : 4.;
    t.drive.gear=3; t.drive.rpm=1800; t.steering=.25;
    CHECK(overturn(t,Body::truck,0.,&hit));
    if (n=="side") return !t.tip.roof() && t.tip.limit>0.;
    if (n=="right") return t.tip.limit<0.;
    if (n=="roof") return t.tip.roof();
    if (n=="once") return !overturn(t,Body::truck,20.,&hit);
    if (n=="contacts") return !t.contacts && std::none_of(t.wheels.begin(),t.wheels.end(),[](auto w){return w.contact;});
    if (n=="off") return t.drive.ignition_off && !t.drive.rpm && t.drive.gear==1;
    const TripInput gas{{Selector::drive,1000,0},-1000};
    CHECK(step_trip(spec,road,gas,t));
    if (n=="yaw") return !t.yaw && t.steering==.25;
    if (n=="slide") return t.x>0 && t.drive.speed_m_s<4. && t.drive.speed_m_s>0;
    if (n=="reverse") return t.x<0 && t.drive.speed_m_s> -3.;
    if (n=="moving") return t.tip.angle>0 && t.tip.angle<t.tip.limit;
    if (n=="clock") return t.drive.tick==1;
    t.tip.angle=t.tip.limit-.001;
    CHECK(step_trip(spec,road,gas,t));
    if (n=="land") return (t.events&impact) && t.dents[4]>0;
    if (n=="roof_stop") return t.tip.angle>3.14 && !t.tip.rate;
    t.drive.speed_m_s=.001;
    CHECK(step_trip(spec,road,gas,t));
    if (n=="stop") return !t.drive.speed_m_s && !t.drive.rpm;
    if (n=="no_repeat") return !(t.events&impact);
    const auto x=t.x;
    CHECK(step_trip(spec,road,gas,t));
    return n=="throttle" && t.x==x && !t.drive.speed_m_s;
}

bool roles(Name n) {
    auto mafia=pw::variant(false);
    mafia.mafia=true; mafia.id=10;
    auto police=pw::variant();
    if (n=="dealer" || n=="owner" || n=="criminal") {
        auto civilian=mafia;
        civilian.price=mafia.price=police.price=10000;
        civilian.trucker=mafia.trucker=police.trucker=true;
        civilian.mafia=false;
        if (n=="dealer") return !model::driveable(police);
        if (n=="criminal") return !model::driveable(mafia);
        return model::driveable(civilian) && civilian.slot==police.slot;
    }
    if (n=="civil") return traffic_candidate(pw::variant(false)) && !traffic_candidate(mafia);
    if (n=="police") { police.traffic=true; return !traffic_candidate(police); }
    pw::World w(1);
    const auto add=[&](Variant v) { return w.flow.gang(w.cars,w.walls,{pw::car()},{v},w.route,PatrolStart{0,0,35.,4.}); };
    if (n=="duplicate") { mafia.police=true; return !add(mafia); }
    if (n=="ordinary") return !add(pw::variant(false));
    if (n=="truck") { mafia.kind=VehicleKind::lorry; return !add(mafia); }
    if (n=="wrong") { ++mafia.slot; return !add(mafia); }
    if (n=="stationary") return !w.add({{0,0,55.,1.,90}});
    if (n=="bad_speed") return !w.add({{0,0,55.,0.,5}});
    CHECK(w.add({{0,0,55.,0.,90}}) && add(mafia));
    const auto& a=w.cars.at(1);
    const auto& b=w.cars.at(0);
    if (n=="slot") return a.slot==b.slot && a.variant!=b.variant;
    if (n=="duties") return a.patrol && !a.gang && !b.patrol && b.gang;
    if (n=="identity") return a.revision!=b.revision && !a.priority() && !b.priority();
    if (n=="repeat") return !add(mafia);
    w.player.cab={10.,0.,0.,0.}; w.player.speed=30.; w.flow.consignment(0,8000.);
    w.run(1);
    if (n=="signal") return a.priority() && !b.priority();
    if (n=="target") return w.flow.street().challenger==b.revision;
    return n=="separate" && w.flow.patrols().detected==1 && w.flow.street().demands==1;
}

bool controls(Name n) {
    auto spec=service_stand::truck();
    auto filter=KeyPedals::for_load(spec,350,Keyboard::freight);
    const auto keys=Keys::parse("UP,CTRL,ENTER,F5,F6,F11,F12,0,3,7,A,T",Bindings{}).value();
    Shifter lever;
    lever.reset({});
    CHECK(lever.press(Key::a,true,false,spec,0.));
    const auto in=lever.couple(lever.pedals(filter,keys,4.),true);
    if (n=="braking") {
        auto down=Keys::parse("DOWN",Bindings{}).value();
        for (int i=0;i<28;++i) lever.pedals(filter,down,4.);
        auto held=HeldControls::capture(down,filter,lever);
        auto copy=HeldControls::decode(held.encode(),29);
        return copy && copy->pedals.step(DriveKey::down,4.).brake==filter.step(DriveKey::down,4.).brake;
    }
    const auto saved=HeldControls::capture(keys,filter,lever);
    auto words=saved.encode();
    if (n=="unknown") words[0]|=1u<<24;
    if (n=="buttons") {
        // Bit 17 is T. Reject every unassigned service bit, including
        // combinations with held road controls and a valid gear.
        CHECK((words[5]&(1u<<17)) && HeldControls::decode(words,1));
        for (unsigned bit=18;bit<32;++bit) {
            auto invalid=words;
            invalid[5]|=1u<<bit;
            if (HeldControls::decode(invalid,1)) return false;
        }
        return true;
    }
    if (n=="gear") words[1]=15;
    if (n=="long") ++words[2];
    if (n=="both") words[3]=1;
    if (n=="load") words[4]|=31;
    if (n=="launch") words[4]|=25u<<8;
    if (n=="recent") words[4]|=15u<<16;
    if (n=="delay") words[4]|=40u<<24;
    if (words!=saved.encode()) return !HeldControls::decode(words,1);
    auto restored=HeldControls::decode(words,1);
    CHECK(restored);
    Shifter shift;
    KeyPedals pedals;
    Keys held;
    restored->apply(held,pedals,shift);
    if (n=="held") return held.held==keys.held;
    if (n=="gearbox") return shift.gear()==lever.gear() && shift.off()==lever.off();
    if (n=="ramp") return shift.pedals(pedals,held,4.).pedals.throttle==lever.pedals(filter,keys,4.).pedals.throttle;
    if (n=="ctrl") return held[Key::ctrl] && held[Key::seven] && held[Key::zero] && held[Key::f12];
    if (n=="bounds") return !HeldControls::decode(words,0);
    if (n=="release") return !HeldControls::capture({},{},lever).active();
    if (n=="career" || n=="career_short" || n=="career_crc" || n=="career_mask") {
        auto t=CareerTape::begin(Employment::start(firm_stand::fleet()[0],capital)->save({})).value();
        CHECK(t.sample(in,DepotAction::load,false,false));
        auto b=t.save({},saved);
        if (n=="career_short") b.resize(b.size()-4);
        if (n=="career_crc") b.back()^=1;
        if (n=="career_mask") {
            b[b.size()-5]=255;
            const auto sum=detail::checksum({b.data(),b.size()-4});
            for (unsigned i=0;i<4;++i) b[b.size()-4+i]=static_cast<std::uint8_t>(sum>>(8*i));
        }
        auto copy=CareerTape::read({b.data(),b.size()});
        return n=="career" ? copy && b[4]==3 && copy->controls().encode()==words && b==copy->save({},copy->controls()) : !copy;
    }
    TripTape t;
    CHECK(t.sample(in,false));
    auto b=t.save(15,20,{},0,saved);
    if (n=="trip_short") b.pop_back();
    if (n=="trip_crc") b.back()^=1;
    if (n=="trip_version") b[4]=2;
    const auto copy=TripTape::read({b.data(),b.size()});
    if (n=="trip") return copy && b[4]==3 && copy->controls().encode()==words && b==copy->save(15,20,{},0,copy->controls());
    return (n=="trip_short" || n=="trip_crc" || n=="trip_version") && !copy;
}

bool buttons(Name n) {
    auto d=start();
    RoadDesk desk;
    if (n=="unloaded") return !desk.shortcut(d,Key::f12);
    d.step(DepotAction::load);
    if (n=="other") return !desk.shortcut(d,Key::nine);
    std::string label(n);
    if (label.front()=='f') label.front()='F';
    const auto key=parse_key(label);
    if (!key) return false;
    const auto command=desk.shortcut(d,*key);
    if (!command) return false;
    const auto value=road_name(*command);
    constexpr Name actions[]={"cb-help","cb-yield","cb-dump","cb-waive","cb-escort","cb-target","cb-detain","cb-truce","cb-attack"};
    if (n.size()==1 && n[0]>='0' && n[0]<='8') return value==actions[n[0]-'0'];
    if (n=="f5") return value=="cb-toggle";
    if (n=="f6") return value=="cb-call";
    if (n=="f8") return value=="Open";
    if (n=="f9") return value=="AllRepairs";
    if (n=="f10") return value=="Pay";
    if (n=="f11") return value=="cb-confirm";
    return n=="f12" && value=="rescue";
}

bool test(Name key) {
    const auto sep=key.find('.');
    if (sep==key.npos) return false;
    const auto group=key.substr(0,sep),n=key.substr(sep+1);
    if (group=="button") return buttons(n);
    if (group=="keys") return controls(n);
    if (group=="fly") return fly(n);
    if (group=="patrol") return patrol(n);
    if (group=="fire") return fire(n);
    if (group=="block") return block(n);
    if (group=="glass") return glass(n);
    if (group=="seize") return seize(n);
    if (group=="loss") return loss(n);
    if (group=="roll") return roll(n);
    if (group=="roles") return roles(n);
    return false;
}
} // namespace

int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
