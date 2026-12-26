#include "atomic.hpp"
#include "check.hpp"
#include <reht2/sim/steering.hpp>
#include <reht2/presentation/hud.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>

#include <cmath>
#include <limits>
#include <string_view>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using sim::VehicleUse;
using sim::Help;
constexpr auto call=Help::emergency;
constexpr auto cash=40000000000ll;
constexpr auto bill=1153000009ll;

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    v.tank_l=255.0000152587890625f;
    v.full_load_s=800;
    return v;
}

Delivery trip(std::uint64_t initial=cash,std::uint32_t seed=42) {
    auto v=truck();
    Order o;
    o.seed=seed;
    o.from="0101";
    o.to="0200";
    Product item{"ITEM",0,Body::truck,5.,.25,100,.8,.75};
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,initial,0,0,item};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    return std::get<Delivery>(Delivery::create(o,std::move(r),v));
}

void help_trial(std::string_view name) {
    using K=sim::RadioKey;
    using R=sim::Reception;
    constexpr auto dry_price=653000009ll;
    const auto funds=name=="equal" ? dry_price : name=="short" ? dry_price-1 :
                     name=="surplus" ? dry_price+1 : cash;
    auto g=trip(static_cast<std::uint64_t>(funds),name=="refuse" ? 1000 : 42);
    const auto press=[&](K key){return g.press_radio(key);};
    CHECK(g.enable_race({},{}));
    if (name!="no_service") CHECK(g.enable_fuel(name=="full" ? 1 : name=="moving" ? .2 : 0));
    g.step(DepotAction::load);
    CHECK(press(K::toggle)==R::ok && g.radio().selected()->id==129);
    CHECK(press(K::help)==R::unavailable && !g.pending_help());
    CHECK(press(K::call)==R::ok && press(K::dump)==R::unavailable);
    if (name=="no_service" || name=="refuse") {
        const auto result=name=="no_service" ? R::unavailable : R::refused;
        CHECK(press(K::help)==result && press(K::scan)==R::ok && press(K::help)==result);
        CHECK(press(K::confirm)==R::unavailable && !g.pending_help() && g.calls().empty());
        return;
    }
    CHECK(press(K::help)==R::ok && !g.pending_offer() && g.pending_help()->station.id==129);
    const auto price=g.pending_help()->quote.price_micro;
    CHECK(press(K::help)==R::unavailable && press(K::yield)==R::unavailable);
    CHECK(!g.service_spent_micro() && g.balance_micro()==funds && g.calls().empty());
    if (name=="back" || name=="off" || name=="lost" || name=="drop" || name=="emergency") {
        if (name=="back") CHECK(press(K::back)==R::ok && g.radio().mode()==sim::RadioMode::talking);
        if (name=="off") CHECK(press(K::toggle)==R::ok && g.radio().mode()==sim::RadioMode::off);
        if (name=="drop") g.step(DepotAction::drop);
        if (name=="emergency") CHECK(g.rescue() && !g.calls()[0].helper && !g.pending_help());
        if (name=="lost") {
            for (unsigned i=0;i<3*hz;++i) g.step(DepotAction::none,DriveKey::release);
            CHECK(!g.pending_help() && press(K::scan)==R::lost);
        }
        CHECK(!g.pending_help() && press(K::confirm)!=R::ok);
        CHECK(g.service_spent_micro()==(name=="emergency" ? bill : 0));
        return;
    }
    if (name=="moving") {
        for (unsigned i=0;i<hz;++i) g.step(DepotAction::none,DriveKey::kickdown);
        CHECK(g.state().drive.speed_m_s>0 && g.pending_help()->quote.price_micro==price);
        CHECK(g.vehicle_use()->quote(Help::motorist)->price_micro>price);
    } else CHECK(price==(name=="full" ? 500000000ll : dry_price));
    const auto tick=g.state().tick;
    const auto odometer=g.vehicle_use()->distance_m();
    const auto paid=funds>price;
    CHECK(press(K::confirm)==(paid ? R::ok : R::funds) && !g.pending_help());
    CHECK(!g.rescue() && press(K::confirm)==R::unavailable && press(K::help)==R::unavailable);
    CHECK(g.calls().size()==1 && g.calls()[0].helper==129 && g.calls()[0].placed);
    CHECK(g.calls()[0].paid_micro==(paid ? price : 0) && g.calls()[0].quote_micro==price);
    CHECK(g.service_spent_micro()==g.calls()[0].paid_micro && !g.radio_spent_micro());
    CHECK(g.state().tick==tick && g.state().drive.speed_m_s==0 && g.integrity()==1);
    CHECK(g.vehicle_use()->distance_m()==odometer && g.balance_micro()==funds-g.service_spent_micro());
    CHECK(g.vehicle_use()->fuel()==(paid ? name=="full" ? 1 : .3 : 0));
    if (name=="ledger") {
        while (!g.finished()) g.step();
        CHECK(g.success() && g.balance_micro()==funds-price+g.transaction_micro());
        const auto company=Employment::after(g);
        CHECK(company && company->roster().find(Employment::player)->cash==g.balance_micro());
    } else CHECK(name=="full" || name=="short" || name=="equal" || name=="surplus" || name=="moving");
}

void yard_trial(std::string_view name) {
    using sim::YardControl;
    using sim::yard_speed;
    if (name=="envelope") {
        CHECK(yard_speed(42,YardControl::keyboard)>10 && yard_speed(41,YardControl::keyboard)==5);
        CHECK(yard_speed(42,YardControl::lane)==5 && yard_speed(57,YardControl::lane)==10);
        CHECK(yard_speed(0,YardControl::lane)==2 && yard_speed(-1,YardControl::lane)==2);
        double previous=2.;
        for (int i=0;i<2000;++i) {
            const auto v=yard_speed(i*.1,YardControl::lane);
            CHECK(v>=previous && v*v-previous*previous<=.500001);
            previous=v;
        }
        return;
    }
    auto g=trip();
    const auto late=name=="late",queue=name=="queue",legacy=name=="legacy";
    std::vector<sim::Entrant> grid{{truck(),late ? 120u*hz : 1u,Location{700,0,0}}};
    if (queue) grid.push_back({truck(),1,Location{667,0,0}});
    CHECK(g.enable_race({},grid));
    if (legacy) CHECK(!g.enable_fuel(-1));
    else if (name=="resume") CHECK(g.resume_fuel(sim::VehicleUse::create(truck(),1,{})->condition()));
    else CHECK((name=="entry" || queue || late) && g.enable_fuel());
    const auto& r=g.race()->drivers().front();
    g.step(DepotAction::load);
    if (late) {
        while (!g.finished()) g.step();
        CHECK(g.success() && g.state().tick<r.start && !r.finish);
        CHECK(g.finish_race() && r.finish>r.start && g.place()==1);
    } else {
        bool cruising=false;
        while (!g.finished() && !g.race()->complete()) {
            const auto previous=r.drive.position_m;
            g.step(DepotAction::none,DriveKey::release);
            CHECK(r.drive.position_m>=previous);
            if (r.drive.position_m<900 && r.drive.speed_m_s>8) cruising=true;
            if (!legacy && r.drive.position_m>=960) CHECK(r.drive.speed_m_s<5.5);
            if (!r.finish) CHECK(!sim::inside(*g.route().receiver,r.cab));
        }
        CHECK(cruising && !g.finished() && g.place()==grid.size()+1);
    }
    for (const auto& driver:g.race()->drivers()) {
        CHECK(driver.finish && !driver.retired && driver.integrity==1 && !driver.last_hit);
        CHECK(sim::inside(*g.route().receiver,driver.cab) && driver.drive.speed_m_s>0);
        CHECK(legacy ? driver.drive.speed_m_s>5 : driver.drive.speed_m_s<3);
    }
    if (queue) CHECK(r.finish<g.race()->drivers().back().finish);
}

void condition_trial(std::string_view name) {
    constexpr CompanyInputs inputs{11,22,33,44};
    sim::Condition saved{0,{true,true,true,true},850000123,800000001,700000121,1234567,1234567890123ull};
    auto v=truck();
    if (name=="condition") {
        auto u=*VehicleUse::resume(v,saved);
        CHECK(u.condition()==saved && u.equipment().flags()==15 && !u.used_l() && !u.trip_m());
        CHECK(u.capacity()==2.*v.tank_l);
        DriveState d{};
        d.rpm=1800;
        CHECK(u.step(d,{Selector::drive,1000,0},-1.25));
        CHECK(u.condition().odometer_mm==saved.odometer_mm+1250 && u.trip_m()==1.25);
        CHECK(u.tyres()<.8 && u.heat()<.001234567 && u.used_l()>0 && u.fuel()<.85);
        auto next=VehicleUse::resume(v,u.condition());
        CHECK(next && next->condition()==u.condition() && !next->used_l() && !next->trip_m());
        CHECK(next->repair(call,cash) && next->condition().odometer_mm==u.condition().odometer_mm);
        return;
    }
    if (name=="bounds") {
        for (auto field:{&sim::Condition::fuel_ppb,&sim::Condition::tyres_ppb,
                         &sim::Condition::brakes_ppb,&sim::Condition::heat_ppb}) {
            auto bad=saved;
            bad.*field=sim::Condition::full+1;
            CHECK(!VehicleUse::resume(v,bad));
        }
        saved.odometer_mm=sim::Condition::max_mm;
        auto u=*VehicleUse::resume(v,saved);
        CHECK(!u.step({}, {},1) && u.condition()==saved);
        ++saved.odometer_mm;
        CHECK(!VehicleUse::resume(v,saved));
        return;
    }
    auto run=trip();
    CHECK(run.enable_race({},{}));
    if (name=="mismatch") {
        auto bad=saved;
        bad.slot=1;
        CHECK(!run.resume_fuel(bad) && !run.vehicle_use() && !run.initial_condition());
        CHECK(run.resume_fuel(saved) && !run.resume_fuel(saved));
        CHECK(run.initial_condition()==saved);
        return;
    }
    CHECK(run.resume_fuel(saved));
    run.step(DepotAction::load);
    while (!run.finished()) run.step();
    CHECK(run.success());
    auto end=run.vehicle_use()->condition();
    CHECK(end.odometer_mm>saved.odometer_mm && end.fuel_ppb<saved.fuel_ppb);
    sim::Market::Fleet fleet(3);
    for (unsigned i=0;i<3;++i) {
        fleet[i].id=i;
        fleet[i].slot=i==2 ? 1u : 0u;
        fleet[i].kind=VehicleKind::lorry;
        fleet[i].trucker=true;
        fleet[i].price=100+i;
    }
    const ParkingSites sites{{50,SiteKind::market,0,{0,0,0},true}};
    auto company=*Employment::start(fleet[0],cash);
    if (name=="market") CHECK(company.populate(sites,fleet,42,{1,0,0,0}));
    if (name=="receipt" || name=="carry") company=*Employment::after(run);
    else CHECK(company.receive(run));
    CHECK(company.condition()==end);
    auto bytes=company.save(inputs);
    CHECK(!bytes.empty() && bytes.at(4)==4 && valid_company_file({bytes.data(),bytes.size()}));
    const auto load=[&]() {return Employment::load({bytes.data(),bytes.size()},inputs,fleet,sites);};
    auto loaded=std::get<Employment>(load());
    CHECK(loaded.condition()==end && loaded.save(inputs)==bytes);
    if (name=="market") {
        CHECK(loaded.garage() && loaded.market() && loaded.market()->stands().size()==1);
        CHECK(loaded.market()->seed()==company.market()->seed());
    } else if (name=="carry" || name=="receipt") {
        CHECK(!loaded.garage() && !loaded.market());
        auto next=trip(static_cast<std::uint64_t>(run.balance_micro()));
        CHECK(next.enable_race({},{}));
        if (name=="carry") {
            CHECK(next.resume_fuel(*loaded.condition()));
            CHECK(next.vehicle_use()->condition()==end && !next.vehicle_use()->trip_m());
        }
        next.step(DepotAction::load);
        while (!next.finished()) next.step();
        CHECK(next.success());
        if (name=="carry") {
            CHECK(loaded.receive(next) && loaded.condition()->fuel_ppb<end.fuel_ppb);
            CHECK(loaded.condition()->odometer_mm>end.odometer_mm && loaded.now()==run.state().tick+next.state().tick);
            CHECK(!loaded.receive(next));
        } else {
            CHECK(!loaded.receive(next) && loaded.save(inputs)==bytes);
        }
    } else if (name=="trade" || name=="booking") {
        DealerCatalog showroom;
        showroom.models={{0,1},{2}};
        using sim::Deal;
        using sim::DealStatus;
        CHECK(loaded.deal(showroom,fleet,{Deal::trade,0})==DealStatus::unavailable);
        CHECK(loaded.condition()==end);
        ShopTable prices;
        prices.prices.fill(1000);
        const auto value=loaded.valuation(&prices);
        CHECK(value.complete && value.parts==4000000000ll && value.damage>0);
        CHECK(loaded.deal(showroom,fleet,{Deal::trade,1})==DealStatus::unavailable && loaded.save(inputs)==bytes);
        const auto opening=loaded.roster().find(1)->cash;
        if (name=="trade") CHECK(loaded.deal(showroom,fleet,{Deal::trade,1},&prices)==DealStatus::bought);
        else {
            CHECK(loaded.deal(showroom,fleet,{Deal::reserve,2,1000000})==DealStatus::reserved);
            CHECK(loaded.condition()==end);
            bytes=loaded.save(inputs);
            loaded=std::get<Employment>(load());
            CHECK(loaded.condition()==end && loaded.garage()->reserved);
            CHECK(loaded.deal(showroom,fleet,{Deal::collect,0},&prices)==DealStatus::bought);
        }
        const auto charge=name=="trade" ? 101000000ll : 103000000ll;
        CHECK(loaded.roster().find(1)->cash==opening+value.total()-charge);
        CHECK(!loaded.condition() && loaded.save(inputs).at(4)==2);
    } else if (name=="corrupt") {
        const auto initial=bytes;
        const auto start=bytes.size()-4-16-36;
        CHECK(bytes[start]==2);
        const auto word=[&](std::size_t p,std::uint32_t val) {
            for (unsigned i=0;i<4;++i) bytes[p+i]=static_cast<std::uint8_t>(val>>(i*8));
        };
        const auto seal=[&] {
            word(8,static_cast<std::uint32_t>(bytes.size()));
            word(bytes.size()-4,session::detail::checksum({bytes.data(),bytes.size()-4}));
            CHECK(valid_company_file({bytes.data(),bytes.size()}));
            CHECK(std::holds_alternative<base::Diagnostic>(load()));
        };
        for (auto offset:{0u,4u,8u,12u,16u,20u,24u,32u}) {
            bytes=initial;
            word(start+offset,offset==4 ? 1u : std::numeric_limits<std::uint32_t>::max());
            CHECK(!valid_company_file({bytes.data(),bytes.size()}));
            seal();
        }
        bytes=initial;
        bytes.erase(bytes.begin()+static_cast<std::ptrdiff_t>(start));
        seal();
    } else CHECK(false);
}

void trial(std::string_view name) {
    auto v=truck();
    auto u=*VehicleUse::create(v);
    auto dry=*VehicleUse::create(v,0);
    DriveState d{};
    d.rpm=1800;
    const DriverInput throttle{Selector::drive,1000,0};
    const DriverInput stop{Selector::drive,0,1000};
    const auto nan=std::numeric_limits<double>::quiet_NaN();
    if (name=="spec") {
        CHECK(!VehicleUse::create(v,nan) && !VehicleUse::create(v,1.1) && !VehicleUse::create(v,-.1));
        v.trailer_type_raw=1;
        CHECK(!VehicleUse::create(v));
        v.trailer_type_raw=0;
        v.full_load_s=0;
        CHECK(!VehicleUse::create(v));
        v=truck();
        v.tank_l=std::numeric_limits<float>::infinity();
        CHECK(!VehicleUse::create(v));
    } else if (name=="pressure") {
        auto keys=KeyPedals::for_load(v,0,Keyboard::freight);
        CHECK(!keys.brake_pressure());
        for (int i=1;i<=240;++i) {
            (void)keys.step(DriveKey::down,15.);
            CHECK((keys.brake_pressure()>0)==(i>=14));
            if (i==120) CHECK(std::abs(keys.brake_pressure()-.5005)<1e-12);
        }
        CHECK(std::abs(keys.brake_pressure()-.667)<1e-12);
        (void)keys.step(DriveKey::release,15.);
        CHECK(!keys.brake_pressure());
    } else if (name=="pads") {
        d.speed_m_s=15.;
        auto c=u.condition();
        c.brakes_ppb=500000000;
        for (bool vent:{false,true}) {
            c.equipment.ventilated_brakes=vent;
            auto run=*VehicleUse::resume(v,c);
            CHECK(run.step(d,stop,.1,.5));
            const double work=.4*(vent ? .75 : .55)*.75/hz/(vent ? 2. : 1.);
            CHECK(std::abs(run.heat()-work/10.)<1e-12);
            CHECK(std::abs(run.brakes()-(.5-work/60.))<1e-12);
            const auto prior=run.brakes();
            CHECK(run.step(d,stop,.1,0.) && !run.heat() && run.brakes()==prior);
            for (int i=0;i<120*90 && run.brakes()>0;++i) CHECK(run.step(d,stop,.1,1.));
            CHECK(run.heat()==1 && !run.brakes());
        }
    } else if (name=="invalid") {
        for (double p:{nan,-.01,1.01}) CHECK(!u.step(d,stop,1,p));
        CHECK(!u.step(d,{Selector::reverse,1001,0},1) && !u.step(d,throttle,nan));
        d.rpm=nan;
        CHECK(!u.step(d,throttle,0));
        CHECK(!u.distance_m() && !u.used_l() && u.fuel()==1 && u.tyres()==1);
        CHECK(!VehicleUse::tyres_after(-1,1) && !VehicleUse::tyres_after(1,-2));
    } else if (name=="load" || name=="economy" || name=="tank") {
        const auto twice=name=="tank";
        u=*VehicleUse::create(v,1,{twice,name=="economy"});
        const double work=name=="economy" ? .8 : 1.;
        for (unsigned i=0;i<hz;++i) CHECK(u.step(d,throttle,.1));
        CHECK(std::abs(u.used_l()-v.tank_l*work/800)<1e-10);
        CHECK(u.capacity()==v.tank_l*(twice ? 2 : 1));
        CHECK(std::abs(u.fuel()-(1.-work/(twice ? 1600 : 800)))<1e-12);
    } else if (name=="idle") {
        d.rpm=270;
        CHECK(u.step(d,{},0));
        CHECK(std::abs(u.used_l()-v.tank_l*.15*.05/800/hz)<1e-12);
        CHECK(!u.distance_m() && u.tyres()==1 && u.brakes()==1);
    } else if (name=="empty") {
        u=*VehicleUse::create(v,1e-7);
        CHECK(u.step(d,throttle,0) && u.empty() && u.fuel()==0);
        CHECK(u.step(d,throttle,0) && std::abs(u.used_l()-v.tank_l*1e-7)<1e-12);
    } else if (name=="tyre") {
        CHECK(*VehicleUse::tyres_after(1,15000)==.5 && *VehicleUse::tyres_after(.2,15000)==0);
        CHECK(*VehicleUse::tyres_after(1,15000,true)==.75);
        CHECK(!VehicleUse::tyres_after(1.1,0) && !VehicleUse::tyres_after(1,nan));
    } else if (name=="reverse") {
        d.rpm=-1800;
        CHECK(u.step(d,{Selector::reverse,500,0},-1));
        CHECK(u.step(d,throttle,1) && u.distance_m()==2);
        CHECK(std::abs(u.used_l()-1.5*v.tank_l/800/hz)<1e-11 && u.tyres()<1);
    } else if (name=="heat" || name=="ventilation") {
        const auto cooling=name=="ventilation";
        u=*VehicleUse::create(v,1,{false,false,false,cooling});
        CHECK(u.step(d,stop,0) && !u.heat());
        d.speed_m_s=25;
        for (unsigned i=0;i<21*hz;++i) CHECK(u.step(d,stop,.2));
        if (cooling) CHECK(u.heat()<.6 && u.brakes()>.9);
        else CHECK(u.heat()==1 && u.brakes()==0);
        const auto before=u.brakes();
        for (unsigned i=0;i<5*hz;++i) CHECK(u.step(d,{},0));
        CHECK(u.heat()==0 && u.brakes()==before);
    } else if (name=="gauge") {
        using presentation::fuel_gauge;
        CHECK(fuel_gauge(0).level==0 && fuel_gauge(.001).level==2);
        CHECK(fuel_gauge(.125).level==3 && fuel_gauge(.25).level==4);
        CHECK(fuel_gauge(.875).level==9 && fuel_gauge(1).level==9);
    } else if (name=="warning") {
        using presentation::fuel_gauge;
        CHECK(fuel_gauge(0).warning && fuel_gauge(.01999).warning && !fuel_gauge(.02).warning);
        CHECK(fuel_gauge(.2499).blink && !fuel_gauge(.25).blink && fuel_gauge(0).blink);
    } else if (name=="quote") {
        CHECK(dry.quote(call)->price_micro==bill && dry.quote(call)->litres==.3*v.tank_l);
        CHECK(VehicleUse::create(v,.1)->quote(call)->price_micro==1102000006);
        CHECK(VehicleUse::create(v,.3)->quote(call)->price_micro==1000000000);
        CHECK(VehicleUse::create(v,0,{true})->quote(call)->price_micro==1306000018);
    } else if (name=="tariff") {
        CHECK(dry.quote(Help::motorist)->price_micro==bill-500000000);
        CHECK(!dry.quote(static_cast<Help>(42)));
    } else if (name=="damage") {
        CHECK(dry.quote(call,.5,20.5)->price_micro==bill+2520500000ll);
        CHECK(!u.quote(call,nan) && !u.quote(call,1.1) && !u.quote(call,-1) && !u.quote(call,0,-1));
        CHECK(!u.repair(call,cash,0,nan));
    } else if (name=="high") {
        CHECK(u.repair(call,cash) && u.fuel()==1);
        CHECK(u.quote(call)->litres==0 && u.quote(call)->price_micro==1000000000);
    } else if (name=="restore") {
        d.speed_m_s=30;
        CHECK(dry.step(d,stop,1));
        CHECK(dry.tyres()<1 && dry.brakes()<1 && dry.heat()>0);
        CHECK(!dry.repair(call,bill) && dry.tyres()<1 && dry.empty());
        CHECK(dry.repair(call,bill+1) && dry.fuel()==.3 && dry.tyres()==1 && dry.brakes()==1);
        CHECK(!dry.heat() && dry.distance_m()==1 && dry.used_l()==0);
    } else {
        const auto opening=name=="equal" ? bill : name=="insufficient" ? bill-1 :
                           name=="surplus" ? bill+1 : cash;
        auto run=trip(static_cast<std::uint64_t>(opening));
        CHECK(!run.enable_fuel() && !run.rescue());
        std::vector<Fence> walls;
        if (name=="blocked") walls.push_back({{0,1.8,0},{1,1.8,0}});
        CHECK(run.enable_race(walls,{}));
        const auto moving=name=="stall" || name=="coast" || name=="brake" || name=="tow";
        CHECK(run.enable_fuel(name=="tow" ? 1 : moving ? .005 : 0));
        CHECK(!run.enable_fuel() && !run.rescue());
        run.step(DepotAction::load);
        if (name=="phase") {
            CHECK(!run.enable_fuel() && !dashboard(run).drive.rpm);
            run.step(DepotAction::drop);
            CHECK(!run.rescue() && run.calls().empty());
        } else if (name=="dry") {
            for (int i=0;i<300;++i) run.step(DepotAction::none,DriveKey::kickdown);
            CHECK(!run.progress() && !run.state().drive.speed_m_s && !run.state().drive.rpm);
        } else if (moving) {
            for (int i=0;i<2500 && !run.vehicle_use()->empty();++i)
                run.step(DepotAction::none,DriveKey::kickdown,name=="tow" && i>2475 ? Turn::left : Turn::centre);
            const auto v0=run.state().drive.speed_m_s;
            const auto mm=run.progress();
            const auto odo=run.vehicle_use()->distance_m();
            CHECK(v0>0 && mm>0);
            if (name=="tow") {
                CHECK(std::abs(run.state().road.offset)>.001 && run.rescue() && run.calls()[0].placed);
                CHECK(!run.state().drive.speed_m_s && !run.state().cab.wheel && !run.state().road.offset);
                CHECK(run.progress()<=mm && run.vehicle_use()->distance_m()==odo);
                CHECK(run.vehicle_use()->tyres()==1 && run.state().cargo>0);
                return;
            }
            CHECK(run.vehicle_use()->empty() && run.events().back().name=="fuel_empty");
            const auto last=run.events().size();
            for (unsigned i=0;i<hz;++i) run.step(DepotAction::none,name=="brake" ? DriveKey::down : DriveKey::kickdown);
            CHECK(run.events().size()==last && !run.state().drive.rpm && run.progress()>mm);
            CHECK(run.state().drive.speed_m_s<v0);
            if (name=="brake") CHECK(v0-run.state().drive.speed_m_s>1);
            if (name=="coast") CHECK(v0-run.state().drive.speed_m_s<1);
            if (name=="stall") CHECK(run.rescue() && run.calls()[0].paid_micro==bill);
        } else if (name=="expire") {
            while (!run.finished()) run.step();
            CHECK(!run.rescue() && run.events().back().name=="expired");
        } else {
            CHECK(run.rescue() && run.calls().size()==1 && run.calls().front().quote_micro==bill);
            if (name=="equal" || name=="insufficient") {
                CHECK(run.vehicle_use()->empty() && run.calls()[0].placed && run.balance_micro()==opening);
                CHECK(!run.service_spent_micro() && run.events().back().name=="rescue_funds");
                return;
            }
            CHECK(run.service_spent_micro()==bill && !run.radio_spent_micro() && run.balance_micro()==opening-bill);
            CHECK(run.vehicle_use()->fuel()==.3 && dashboard(run).service->fuel==.3 && run.state().drive.rpm>0);
            if (name=="duplicate") {
                CHECK(!run.rescue() && run.calls().size()==1 && run.balance_micro()==opening-bill);
                run.step();
                CHECK(run.rescue() && run.calls().size()==2 && run.calls().back().paid_micro>1000000000);
            } else if (name=="ledger") {
                while (!run.finished()) run.step();
                CHECK(run.success() && run.balance_micro()==cash-bill+run.transaction_micro());
                const auto company=Employment::after(run,1234);
                CHECK(company && company->roster().find(Employment::player)->cash==run.balance_micro());
                CHECK(!run.rescue());
            } else if (name=="cancel") {
                run.step(DepotAction::drop);
                CHECK(!run.success() && run.transaction_micro()<0 && run.balance_micro()==cash-bill+run.transaction_micro());
            } else if (name=="surplus") CHECK(run.balance_micro()==1);
            else if (name=="blocked") CHECK(!run.calls().front().placed && !run.progress());
            else CHECK(false);
        }
    }
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        if (name.substr(0,5)=="save_") condition_trial(name.substr(5));
        else if (name.substr(0,5)=="help_") help_trial(name.substr(5));
        else if (name.substr(0,5)=="yard_") yard_trial(name.substr(5));
        else trial(name);
        return true;
    });
}
