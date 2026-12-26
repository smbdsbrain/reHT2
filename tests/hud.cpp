#include "atomic.hpp"
#include "check.hpp"

#include <reht2/presentation/hud.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/sim/drive.hpp>

#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace presentation;
using namespace session;

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    return v;
}

Delivery trip(bool heavy=false) {
    auto v=truck();
    Order o;
    o.from="0101";
    o.to="0200";
    Product item{"ITEM",0,Body::truck,heavy ? 50. : 5.,.25,100,.8,.75};
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,79000000,0,0,item};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    return std::get<Delivery>(Delivery::create(o,std::move(r),v));
}

void instruments_test(std::string_view name) {
    DriveState s{};
    if (name=="speed") {
        s.speed_m_s=4.999;
        CHECK(instruments(s).speed==17);
        s.speed_m_s=5;
        CHECK(instruments(s).speed==18);
        s.speed_m_s=100;
        CHECK(instruments(s).speed==360);
    } else if (name=="mph") {
        s.speed_m_s=-20;
        CHECK(instruments(s,SpeedUnit::mph).speed==45 && instruments(s).speed==72);
    } else if (name=="rpm") {
        CHECK(!instruments(s).rpm100);
        s.rpm=1999.9999;
        CHECK(instruments(s).rpm100==19);
        s.rpm=2000;
        CHECK(instruments(s).rpm100==20);
        s.rpm=5000;
        CHECK(instruments(s).rpm100==50);
    } else if (name=="idle") {
        auto v=synthetic_vehicle();
        v.peak_rev_s=30;
        CHECK(std::abs(sim::tachometer(v,s,{})-270)<1e-8);
        CHECK(std::abs(sim::tachometer(v,s,{Selector::neutral,500,0})-2700)<1e-8);
        v.peak_rev_s=40;
        CHECK(std::abs(sim::tachometer(v,s,{})-360)<1e-8);
        CHECK(!sim::tachometer(v,s,{Selector::reverse,1001,0}));
    } else if (name=="clutch") {
        auto v=synthetic_vehicle();
        v.peak_rev_s=30;
        v.final_drive=2;
        v.ratios[2]=4;
        v.ratios[0]=-4;
        v.wheel_radius_m=.5f;
        s.gear=2;
        s.speed_m_s=7.5*3.141592653589793/8;
        CHECK(std::abs(sim::tachometer(v,s,{Selector::drive,250,0})-675)<1e-8);
        s.speed_m_s*=-2;
        s.gear=0;
        CHECK(std::abs(sim::tachometer(v,s,{Selector::reverse,500,0})-900)<1e-8);
    } else if (name=="finance") {
        Hud h;
        CHECK(!info_bars(h).capital);
        h.vehicle_price=22000;
        h.cash_micro=40000000000ll;
        const auto b=info_bars(h);
        CHECK(b.capital && b.capital->cash==101 && b.capital->vehicle==56);
        h.cash_micro=-90000000000ll;
        CHECK(info_bars(h).capital->cash==0 && info_bars(h).capital->vehicle==158);
        h.vehicle_price=0;
        h.cash_micro=0;
        CHECK(!info_bars(h).capital->cash && !info_bars(h).capital->vehicle);
    } else if (name=="f3") {
        Hud h;
        CHECK(!info_bars(h).estimate && !info_bars(h).mass && !info_bars(h).volume);
        auto& o=h.order.emplace();
        o.maximum_micro=3000000;
        o.estimate_micro=2000000;
        o.load={170,8.5};
        o.capacity={1000,10};
        const auto bars=info_bars(h);
        CHECK(bars.estimate==66 && bars.mass==12 && bars.volume==64);
        o.estimate_micro=-5;
        CHECK(!info_bars(h).estimate);
    } else if (name=="gear") {
        CHECK(instruments(s).gear=="N");
        s.gear=0;
        s.speed_m_s=-1;
        CHECK(instruments(s).gear=="R" && instruments(s).speed==3);
        s.gear=2;
        CHECK(instruments(s).gear=="1");
        s.gear=10;
        CHECK(instruments(s).gear=="9");
        s.gear=14;
        CHECK(instruments(s).gear=="13");
    } else if (name=="time") {
        CHECK(countdown(0)=="00:00" && countdown(hz-1)=="00:00");
        CHECK(countdown(hz)=="00:01" && countdown(60*hz-1)=="00:59");
        CHECK(countdown(60*hz)=="01:00" && countdown(100*60*hz)=="100:00");
        CHECK(countdown(max_seconds*hz)=="120:00");
    } else if (name=="bars") {
        CHECK(gauge(100.,100.,99)==99 && gauge(110.,100.,99)==99);
        CHECK(gauge(1.,3.,100)==33 && gauge(-1.,3.,100)==0);
        CHECK(!gauge(4,0,100) && !gauge(1,1,0));
    } else if (name=="limits") {
        s.rpm=std::numeric_limits<double>::quiet_NaN();
        s.speed_m_s=std::numeric_limits<double>::max();
        CHECK(!instruments(s).rpm100 && instruments(s).speed==std::numeric_limits<unsigned>::max());
        CHECK(!gauge(s.rpm,1,100) && !gauge(5,s.rpm,100));
    } else CHECK(false);
}

void permits_test(std::string_view name) {
    sim::Licences licences;
    CHECK(!remaining(licences,0).count);
    CHECK(licences.grant(1,900) && licences.grant(1,200));
    if (name=="first") {
        CHECK(remaining(licences,2).count==2 && remaining(licences,2).left_ticks==198);
        CHECK(remaining(licences,200).count==2 && !remaining(licences,200).left_ticks);
        CHECK(remaining(licences,201).count==1 && remaining(licences,201).left_ticks==699);
        CHECK(licences.count()==2 && licences.first()==200);
    } else if (name=="same") {
        CHECK(licences.grant(3,200));
        CHECK(remaining(licences,200).count==3 && remaining(licences,201).count==1);
        CHECK(!remaining(licences,901).count && !remaining(licences,901).left_ticks);
    } else if (name=="large") {
        constexpr auto max=std::numeric_limits<sim::Licences::Tick>::max();
        CHECK(licences.grant(max-100,max) && remaining(licences,max-1).left_ticks==1);
        CHECK(remaining(licences,max).count==1 && !remaining(licences,max).left_ticks);
    } else CHECK(false);
}

void trip_test(std::string_view name) {
    auto run=trip(name=="mass");
    if (name=="empty") {
        const auto h=dashboard(run);
        CHECK(!h.order && !h.licences.count && !h.vehicle_price && !h.tick);
        CHECK(h.cash_micro==79000000 && instruments(h.drive).gear=="N");
        return;
    }
    if (name=="first" || name=="carry" || name=="finish") {
        CHECK(run.enable_race({},{{truck(),45*hz,Location{10,0,0}}}));
        run.step(DepotAction::load);
        while (!run.finished()) run.step();
        const auto h=dashboard(run);
        CHECK(run.success() && !h.order && h.cash_micro==79000000+run.transaction_micro());
        CHECK(h.tick==run.state().tick && h.licences.count==1 && h.licences.left_ticks>0);
        if (name=="finish") {
            CHECK(run.finish_race() && run.race()->tick()>h.tick);
            CHECK(dashboard(run).licences.left_ticks==h.licences.left_ticks);
        } else if (name=="carry") {
            const auto prior=Employment::after(run,1234567);
            CHECK(prior);
            auto next=trip();
            next.step(DepotAction::load);
            const auto live=dashboard(next,&*prior);
            CHECK(live.licences.count==1 && live.licences.left_ticks+1==h.licences.left_ticks);
        }
        return;
    }
    if (name=="rank" || name=="rival") {
        CHECK(run.enable_race({},{{truck(),2,Location{750,0,0}}}));
        run.step(DepotAction::load);
        auto h=dashboard(run);
        CHECK(h.order && h.order->place==1 && h.order->field==1);
        run.step(DepotAction::none,DriveKey::release);
        h=dashboard(run);
        CHECK(h.order && h.order->place==2 && h.order->field==2);
        CHECK(h.order->estimate_micro==std::llround(run.rate()*1e6));
        CHECK(h.order->maximum_micro==std::llround(run.gross()*1e6) && !run.ahead());
        if (name=="rival") {
            while (!run.finished() && !run.ahead()) run.step(DepotAction::none,DriveKey::release);
            CHECK(run.ahead() && dashboard(run).order && !dashboard(run).licences.count);
        }
        return;
    }
    run.step(DepotAction::load);
    auto h=dashboard(run);
    CHECK(h.order && h.order->left_ticks==250*hz-1 && h.cash_micro==79000000);
    CHECK(!h.order->field && !h.order->place && h.order->maximum_micro==h.order->estimate_micro);
    if (name=="volume") {
        CHECK(h.order->load.kg==170 && h.order->load.m3==8.5);
        CHECK(gauge(h.order->load.m3,h.order->capacity.m3,1000)==850);
    } else if (name=="mass") {
        CHECK(h.order->load.kg==850 && h.order->load.m3==4.25);
        CHECK(gauge(h.order->load.kg,h.order->capacity.kg,1000)==850);
    } else if (name=="loss") {
        CHECK(run.impact(10));
        auto after=dashboard(run);
        CHECK(after.order && after.order->integrity==.95);
        CHECK(after.order->maximum_micro==h.order->maximum_micro);
        CHECK(after.order->estimate_micro==std::llround((run.gross()-run.charge())*1e6));
        CHECK(after.order->estimate_micro<h.order->estimate_micro && after.cash_micro==h.cash_micro);
        CHECK(run.rival_arrived() && dashboard(run).order->estimate_micro<after.order->estimate_micro);
        CHECK(run.impact(1000) && !dashboard(run).order);
    } else if (name=="expiry") {
        while (run.state().tick<run.deadline()) run.step(DepotAction::none,DriveKey::release);
        CHECK(dashboard(run).order && !dashboard(run).order->left_ticks);
        run.step();
        CHECK(!dashboard(run).order && dashboard(run).cash_micro<0);
    } else if (name=="cancel") {
        run.step(DepotAction::drop);
        CHECK(!dashboard(run).order && dashboard(run).cash_micro==run.balance_micro());
    } else if (name=="drive") {
        for (int i=0;i<500;++i) run.step(DepotAction::none,DriveKey::up);
        const auto next=dashboard(run);
        CHECK(next.tick==501 && next.drive.speed_m_s==run.state().drive.speed_m_s);
        CHECK(next.drive.speed_m_s>0 && next.drive.gear>1 && next.drive.rpm==run.state().drive.rpm);
        CHECK(next.order->left_ticks==h.order->left_ticks-500);
    } else CHECK(false);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view name) {
        if (name.substr(0,5)=="read.") instruments_test(name.substr(5));
        else if (name.substr(0,7)=="permit.") permits_test(name.substr(7));
        else trip_test(name);
        return true;
    });
}
