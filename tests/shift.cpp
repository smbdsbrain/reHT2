#include "atomic.hpp"
#include "check.hpp"
#include <reht2/session/road_desk.hpp>
#include <reht2/session/shift.hpp>
#include <reht2/session/trip_tape.hpp>
#include <reht2/session/detail/record.hpp>
#include <reht2/session/player.hpp>
#include <reht2/session/freight_world.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/sim/roam.hpp>
#include <cmath>
#include <algorithm>
#include <limits>

namespace {
using namespace reht2;
using namespace session;
using namespace model;
using Name=std::string_view;
using A=sim::ShopAction;
using K=sim::ShopKey;
using B=RoadButton;
using R=sim::RadioKey;
using P=sim::ShopPhase;
constexpr auto cash=40000000000ll;
constexpr TripInput gas{{Selector::drive,1000,0}};

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    v.tank_l=255;
    v.full_load_s=800;
    return v;
}

Employment owner() {
    Variant v;
    v.slot=truck().slot;
    v.kind=VehicleKind::lorry;
    v.price=10000;
    v.trucker=true;
    return Employment::start(v,cash).value();
}

Delivery contract(double fuel=.7,std::int64_t balance=cash,const sim::Condition* condition=nullptr,
                  unsigned wins=0,std::string from="0101",unsigned seed=42) {
    auto v=truck();
    Order o;
    o.from=from; o.to=from=="0201" ? "0100" : "0200"; o.seed=seed;
    Product product{"PARTS",0,Body::truck,5.,.25,100,.8,.75};
    o.bill=Waybill{"PARTS",v.slot,0,1000000000,static_cast<std::uint64_t>(balance),0,0,product};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{50,0,0},50000},{{205,0,0},205000}};
    r.legs={{"first",50000,false},{"last",205000,false}};
    r.pricing=FreightDistances{205,2500};
    r.receiver=ReceivingArea{{205,0,0},1,0,7.5,2,2,o.to=="0100" ? 100u : 200u};
    auto d=std::get<Delivery>(Delivery::create(o,r,v));
    CHECK(d.enable_race({}, {}, {},wins));
    CHECK(condition ? d.resume_fuel(*condition) : d.enable_fuel(fuel));
    return d;
}

Trip start(double x=0) {
    RoadCell first;
    first.id=1; first.name="first";
    first.levels={0}; first.level_material={1};
    auto last=first;
    last.id=2; last.name="last";
    first.exits.push_back({"last",{50,20,-1},{50,-20,4},2});
    auto window=std::make_shared<RoadWindow>();
    window->cells={first,last};
    Passage road;
    road.world=window;
    return Trip::create(truck(),road,{x,0,0,0}).value();
}
Stations sites(bool pump=true) {
    Stations data;
    data.table.prices.fill(120);
    data.sites.push_back({"yard","first",{0,0,0},1,0,12,8,pump,1,pump ? 0u : option_mask});
    return data;
}
struct Cab {
    Delivery d;
    Trip t=start();
    RoadDesk desk;
    explicit Cab(Delivery run=contract()):d(std::move(run)) {}
    void tick(TripInput sample=gas,DepotAction a=DepotAction::none) {
        CHECK(d.step_world(t,sample,a));
        CHECK(d.state().tick==t.state().drive.tick && d.state().cab.x==t.state().x);
    }
    void load() { tick(gas,DepotAction::load); }
    void shop(bool pump=true,sim::ShopMode mode=sim::ShopMode::manual) {
        CHECK(d.enable_stations(sites(pump),mode));
        load(); tick({});
    }
    void drive(unsigned n) { while (n-- && !d.finished()) tick(); }
    const auto& visit() const { return d.stations()->visit(); }
    RoadReply press(RoadKey k) {
        CHECK(desk.press(d,t,k));
        return desk.log().back();
    }
    RoadReply hit(B k) { return press(desk.button(d,k).value()); }
};

bool input(Name n) {
    auto pedals=KeyPedals::for_load(truck(),800,Keyboard::freight);
    ArrowState k;
    auto read=[&](double v=10.) { return keyboard(pedals,k,v); };
    if (n=="left" || n=="right" || n=="centre" || n=="fast" || n=="reverse_steer") {
        k.left=n!="right"; k.right=n=="right" || n=="centre";
        if (n=="left") CHECK(read(0).steer==800);
        if (n=="right") CHECK(read(0).steer==-800);
        if (n=="centre") CHECK(!read().steer);
        if (n=="fast") CHECK(read(80).steer==100);
        if (n=="reverse_steer") CHECK(read(5).steer==read(-5).steer);
    } else if (n=="ctrl" || n=="ctrl_off" || n=="ctrl_single" || n=="both" || n=="brake_ramp" ||
               n=="brake_release" || n=="space" || n=="ctrl_again" || n=="gas_while_turning") {
        k.up=k.left=true;
        for (int i=0;i<23;++i) read();
        k.ctrl=true;
        const auto first=read();
        if (n=="ctrl") CHECK(first.pedals.throttle==500);
        if (n=="gas_while_turning") CHECK(first.steer>0 && first.pedals.throttle && !first.pedals.brake);
        k.ctrl=false;
        if (n=="ctrl_off") CHECK(read().pedals.throttle==219);
        if (n=="ctrl_single") { k.up=false; k.ctrl=true; CHECK(!read().pedals.throttle); }
        if (n=="ctrl_again") { k.up=false; read(); k.up=k.ctrl=true; CHECK(read().pedals.throttle==40); }
        if (n=="space") { k.brake=true; CHECK(read().pedals.brake==1000 && !read().pedals.throttle); }
        k.down=true;
        const auto stop=read();
        if (n=="both") CHECK(!stop.pedals.throttle);
        for (int i=0;i<80;++i) read();
        if (n=="brake_ramp") CHECK(read().pedals.brake>stop.pedals.brake);
        if (n=="brake_release") { k.down=k.up=false; CHECK(!read().pedals.brake); }
    } else if (n=="w" || n=="s" || n=="ws" || n=="back" || n=="forwards" || n=="horn" || n=="absolute_brake") {
        k.gas=n=="w" || n=="ws" || n=="forwards";
        k.reverse=n=="s" || n=="ws" || n=="back";
        k.horn=n=="horn"; k.brake=n=="absolute_brake";
        const auto sample=read(n=="forwards" ? -10. : n=="back" ? 10. : 0.);
        if (n=="w") CHECK(sample.pedals.throttle==1000 && sample.pedals.selector==Selector::drive);
        else if (n=="s") CHECK(sample.pedals.throttle==1000 && sample.pedals.selector==Selector::reverse);
        else if (n=="horn") CHECK(sample.horn && !sample.pedals.throttle);
        else CHECK(!sample.pedals.throttle && sample.pedals.brake==1000);
    } else return false;
    return true;
}

bool keys(Name n) {
    if (n=="cb_roundtrip") {
        for (unsigned i=0;i<17;++i) {
            const auto code=static_cast<R>(i);
            CHECK(std::get<R>(*road_key(road_name(code)))==code);
        }
    } else if (n=="shop_roundtrip") {
        for (auto k:{"Open","Level 0","Level 100","Option 18","Repair 6","Pay","Cancel","All","AllRepairs"})
            CHECK(road_name(*road_key(k))==k);
    } else if (n=="no_skip") CHECK(!road_key("Wait 120"));
    else if (n=="wrong_option") CHECK(!road_key("Option 19"));
    else if (n=="negative") CHECK(!road_key("Level -1"));
    else if (n=="suffix") CHECK(!road_key("cb-help0"));
    else if (n=="prefix") CHECK(!road_key("toggle"));
    else if (n=="zero") CHECK(!road_key(""));
    else if (n=="overflow") CHECK(!road_key("Repair 42949672960"));
    else if (n=="rescue_key") CHECK(std::holds_alternative<Rescue>(*road_key("rescue")));
    else if (n=="no_clock" || n=="wrong_clock" || n=="wrong_pose" || n=="bad_index" || n=="bad_wait" || n=="bad_radio") {
        Cab c;
        auto t=start(n=="wrong_pose" ? 1 : 0);
        if (n!="no_clock") c.load();
        if (n=="wrong_pose") CHECK(t.step({})==Step::advanced);
        if (n=="bad_index") CHECK(!c.desk.press(c.d,c.t,K{A::option,19}));
        else if (n=="bad_wait") CHECK(!c.desk.press(c.d,c.t,K{A::wait,100}));
        else if (n=="bad_radio") CHECK(!c.desk.press(c.d,c.t,static_cast<R>(77)));
        else CHECK(!c.desk.press(c.d,t,Rescue{}));
        CHECK(c.desk.log().empty() && c.d.calls().empty());
    } else return false;
    return true;
}

bool pump(Name n) {
    Cab c;
    c.shop();
    if (n=="near") CHECK(c.visit().phase()==P::nearby);
    else if (n=="repeat") CHECK(!c.desk.button(c.d,B::select,true));
    else if (n=="arcade") {
        Cab auto_fill; auto_fill.shop(true,sim::ShopMode::arcade); auto_fill.tick();
        CHECK(auto_fill.visit().receipts()==1 && auto_fill.d.service_spent_micro()>0);
    } else if (n=="moving") {
        c.drive(48); CHECK(c.press(K{A::open}).result=="moving");
    } else if (n=="outside") {
        c.drive(400); CHECK(c.press(K{A::open}).result=="unavailable");
    } else if (n=="priority" || n=="open" || n=="pause" || n=="blocked_cb" || n=="blocked_tow" ||
               n=="level_up" || n=="level_down" || n=="level_max" || n=="level_min" || n=="cancel" ||
               n=="no_quantity" || n=="station_quote" || n=="empty_bank" || n=="drop_in_shop") {
        c.press(R::toggle);
        CHECK(c.hit(B::select).result=="ok");
        if (n=="priority") CHECK(c.d.radio().mode()==sim::RadioMode::tuning && RoadDesk::ordering(c.d));
        if (n=="open") CHECK(c.visit().open() && c.visit().rate());
        if (n=="pause") { c.drive(60); CHECK(c.d.state().tick==2 && c.d.race()->tick()==2 && c.t.state().x==0); }
        if (n=="blocked_cb") CHECK(c.press(R::call).result=="unavailable");
        if (n=="blocked_tow") CHECK(c.press(Rescue{}).result=="unavailable" && c.d.calls().empty());
        const auto target=c.visit().target();
        if (n=="level_up") { c.hit(B::plus); CHECK(c.visit().target()==target+5); }
        if (n=="level_down") { c.hit(B::minus); CHECK(c.visit().target()==target-5); }
        if (n=="level_max") { c.press(K{A::target,99}); c.hit(B::plus); CHECK(c.visit().target()==100); }
        if (n=="level_min") { c.press(K{A::target,2}); c.hit(B::minus); CHECK(!c.visit().target()); }
        if (n=="cancel") { c.hit(B::back); c.tick(); CHECK(c.d.balance_micro()==cash && c.d.state().tick==3); }
        if (n=="no_quantity") CHECK(c.hit(B::select).result=="unchanged");
        if (n=="station_quote") CHECK(c.press(K{A::target,95}).quote>0 && !c.d.service_spent_micro());
        if (n=="empty_bank") {
            Cab poor(contract(.6,0)); poor.shop(); poor.hit(B::select); poor.press(K{A::target,100});
            CHECK(poor.hit(B::select).result=="funds" && !poor.visit().receipts());
        }
        if (n=="drop_in_shop") { c.tick({},DepotAction::drop); CHECK(c.d.finished() && !c.visit().receipts()); }
    } else if (n=="fuel_clock" || n=="no_departure" || n=="pump_time" || n=="pump_wait" || n=="pump_cancel" ||
               n=="pump_once" || n=="pump_exact" || n=="pump_early" || n=="pump_resume" || n=="pump_start" ||
               n=="pump_locked" || n=="pump_ledger" || n=="pump_cargo" || n=="pump_use") {
        c.hit(B::select); c.press(K{A::target,100}); c.hit(B::select);
        const auto ticks=c.visit().remaining();
        const auto quote=c.visit().quote();
        const auto initial=c.d.vehicle_use()->fuel();
        CHECK(ticks>1 && quote>0);
        if (n=="pump_time") CHECK(ticks==static_cast<unsigned>(std::ceil(c.visit().requested()*12.-1e-8)));
        if (n=="pump_locked") CHECK(!c.desk.button(c.d,B::plus) && !c.desk.button(c.d,B::select));
        if (n=="pump_start") CHECK(!c.visit().receipts() && c.visit().phase()==P::pumping);
        c.drive(ticks-1);
        if (n=="fuel_clock") CHECK(c.d.state().tick==ticks+1 && c.d.race()->tick()==ticks+1);
        if (n=="no_departure") CHECK(c.t.state().x==0 && !c.d.state().drive.speed_m_s);
        if (n=="pump_early") CHECK(c.d.vehicle_use()->fuel()==initial && c.visit().remaining()==1 && !c.visit().receipts());
        if (n=="pump_wait") CHECK(c.visit().dispensed()>0 && c.visit().dispensed()<c.visit().requested());
        if (n=="pump_cancel") {
            c.hit(B::back); CHECK(c.d.balance_micro()==cash && c.d.vehicle_use()->fuel()==initial);
            return true;
        }
        c.tick();
        if (n=="pump_exact") CHECK(c.d.vehicle_use()->fuel()==1 && c.visit().receipts()==1);
        if (n=="pump_ledger") CHECK(c.d.service_spent_micro()==quote && c.d.balance_micro()==cash-quote);
        if (n=="pump_cargo") CHECK(c.d.state().cargo==c.d.order().kilograms && c.d.integrity()==1.);
        if (n=="pump_use") CHECK(c.d.events().back().name=="refuel" && c.d.events().back().tick==ticks+2);
        if (n=="pump_once") { c.drive(60); CHECK(c.visit().receipts()==1 && c.d.balance_micro()==cash-quote); }
        if (n=="pump_resume") { c.drive(50); CHECK(c.d.state().drive.speed_m_s>0 && c.t.state().x>0); }
    } else return false;
    return true;
}
bool workshop(Name n) {
    if (n=="option_wrap" || n=="option_scroll" || n=="option_buy" || n=="option_price" ||
        n=="option_cancel" || n=="option_remove" || n=="workshop_noop" || n=="repair_damage" ||
        n=="option_repeat" || n=="option_install" || n=="option_unsupported" || n=="shop_priority") {
        sim::Condition damaged;
        damaged.slot=truck().slot;
        damaged.damage_ppb[1]=100000000;
        Cab c(n=="repair_damage" ? contract(.7,cash,&damaged) : contract());
        c.shop(false);
        c.hit(B::select);
        if (n=="workshop_noop") { CHECK(c.press(K{A::pay}).result=="unchanged"); return true; }
        if (n=="repair_damage") {
            c.press(K{A::all_repairs});
            CHECK(c.visit().repairs()!=0 && c.press(K{A::pay}).result=="paid");
            return true;
        }
        if (n=="option_unsupported") { CHECK(c.press(K{A::target,100}).result=="unavailable"); return true; }
        if (n=="shop_priority") { CHECK(!c.desk.button(c.d,B::plus) && c.desk.option()==1); return true; }
        CHECK(!c.desk.button(c.d,B::minus));
        if (n=="option_wrap") CHECK(c.desk.option()==18);
        if (n=="option_repeat") CHECK(!c.desk.button(c.d,B::minus,true) && c.desk.option()==18);
        CHECK(!c.desk.button(c.d,B::plus));
        if (n=="option_scroll") CHECK(!c.desk.option());
        const auto choice=c.hit(B::select);
        if (n=="option_price") CHECK(choice.quote==120000000 && !choice.debit);
        if (n=="option_cancel") { c.hit(B::back); CHECK(c.d.balance_micro()==cash && !c.d.vehicle_use()->equipment().buttons()); }
        else if (n=="option_remove") { c.hit(B::select); CHECK(!c.visit().quote() && !c.visit().options()); }
        else {
            auto paid=c.press(K{A::pay});
            if (n=="option_buy") CHECK(paid.debit==120000000 && c.d.events().back().name=="workshop");
            if (n=="option_install") CHECK(c.d.vehicle_use()->equipment().has(Part::suspension));
        }
    } else return false;
    return true;
}

bool recovery(Name n) {
    if (n=="rescue" || n=="rescue_sync" || n=="rescue_repeat" || n=="rescue_resume" ||
        n=="rescue_quote" || n=="no_fuel" || n=="poor" || n=="second_call" || n=="tow_behind" ||
        n=="no_skip_clock" || n=="no_tow_finish" || n=="tow_nonzero" || n=="tow_stop") {
        const bool moving=n=="tow_nonzero" || n=="tow_stop" || n=="tow_behind";
        Cab c(contract(moving ? 1. : 0.,n=="poor" ? 0 : cash));
        c.load(); c.drive(moving ? 270 : 35);
        if (n=="no_fuel") CHECK(!c.t.state().drive.speed_m_s && !c.t.state().drive.rpm);
        const auto tick=c.d.state().tick,mm=c.d.progress();
        const auto r=c.press(Rescue{});
        CHECK(r.moved && c.d.calls().size()==1);
        if (n=="poor") CHECK(!r.debit && r.result=="funds" && c.d.vehicle_use()->empty());
        else CHECK(r.quote==r.debit && r.debit>0);
        if (n=="rescue") CHECK(c.d.vehicle_use()->fuel()>.29 && c.d.balance_micro()==cash-r.debit);
        if (n=="rescue_quote") CHECK(c.d.calls().front().initial==0 && r.quote==c.d.calls().front().quote_micro);
        if (n=="rescue_sync") CHECK(c.t.state().x==c.t.previous().x && c.t.state().contacts==4 && c.t.state().drive.rpm>0);
        if (n=="rescue_repeat") CHECK(c.press(Rescue{}).result=="unavailable" && c.d.calls().size()==1);
        if (n=="second_call") { c.tick(); CHECK(c.press(Rescue{}).debit>0 && c.d.calls().size()==2); }
        if (n=="no_skip_clock") CHECK(c.d.state().tick==tick && tick==c.t.state().drive.tick && tick==c.d.race()->tick());
        if (n=="tow_nonzero") CHECK(mm>0 && c.d.progress()>0);
        if (n=="tow_stop") CHECK(!c.t.state().drive.speed_m_s && !c.d.state().drive.speed_m_s);
        if (n=="tow_behind") CHECK(c.d.progress()<=mm);
        if (n=="no_tow_finish") CHECK(!c.d.finished() && !c.d.state().received);
        if (n=="rescue_resume") { c.drive(90); CHECK(c.t.state().x>0 && c.t.state().drive.speed_m_s>0); }
    } else if (n=="motorist_quote" || n=="motorist_cancel" || n=="motorist_confirm" || n=="motorist_repeat" ||
               n=="motorist_funds" || n=="motorist_clock" || n=="motorist_resume" || n=="motorist_refused" || n=="motorist_changed") {
        Cab c(contract(0,n=="motorist_funds" ? 0 : cash,nullptr,0,"0101",n=="motorist_refused" ? 999 : 42));
        c.load(); c.press(R::toggle);
        CHECK(c.hit(B::select).result=="ok");
        const auto offer=c.press(R::help);
        if (n=="motorist_refused") { CHECK(offer.result=="refused" && !offer.quote && !c.d.pending_help()); return true; }
        CHECK(offer.result=="ok" && c.d.pending_help());
        if (n=="motorist_quote") CHECK(offer.quote==653000000 && !offer.debit && offer.peer>128);
        if (n=="motorist_cancel") { c.hit(B::back); CHECK(!c.d.pending_help() && !c.d.service_spent_micro()); return true; }
        if (n=="motorist_changed") { c.press(R::toggle); CHECK(!c.press(R::confirm).debit && c.d.calls().empty()); return true; }
        c.tick({});
        const auto reply=c.hit(B::select);
        if (n=="motorist_funds") CHECK(reply.result=="funds" && !reply.debit && c.d.vehicle_use()->empty());
        if (n=="motorist_clock") CHECK(c.d.state().tick==2 && c.t.state().drive.tick==2);
        if (n=="motorist_confirm") CHECK(reply.debit==offer.quote && c.d.calls().back().helper==offer.peer);
        if (n=="motorist_repeat") CHECK(!c.hit(B::select).debit && c.d.calls().size()==1);
        if (n=="motorist_resume") { c.drive(90); CHECK(c.d.vehicle_use()->fuel()>.25 && c.t.state().x>0); }
    } else if (n=="radio_peer" || n=="radio_off" || n=="radio_select" || n=="radio_cycle" || n=="radio_back" ||
               n=="radio_abort" || n=="radio_reject" || n=="radio_charge" || n=="radio_repeat") {
        Cab c;
        c.load();
        if (n=="radio_off") CHECK(!c.desk.button(c.d,B::plus));
        const auto r=c.press(R::toggle);
        if (n=="radio_peer") CHECK(r.result=="ok" && r.peer>128);
        if (n=="radio_select") CHECK(std::get<R>(*c.desk.button(c.d,B::select))==R::call);
        if (n=="radio_cycle") CHECK(std::get<R>(*c.desk.button(c.d,B::minus))==R::previous);
        if (n=="radio_back") CHECK(std::get<R>(*c.desk.button(c.d,B::back))==R::back);
        if (n=="radio_abort") { c.hit(B::back); CHECK(c.d.radio().mode()==sim::RadioMode::off); }
        if (n=="radio_reject") CHECK(c.press(R::confirm).result!="ok");
        if (n=="radio_charge") { c.press(R::help); CHECK(!c.press(R::confirm).debit && c.d.balance_micro()==cash); }
        if (n=="radio_repeat") CHECK(!c.desk.button(c.d,B::plus,true));
    } else return false;
    return true;
}

bool ledger(Name n) {
    auto book=Shift::begin(owner(),truck().slot).value();
    if (n=="town") CHECK(Shift::connects("0200","0201"));
    else if (n=="remote") CHECK(!Shift::connects("0200","0101"));
    else if (n=="receiver") CHECK(!Shift::connects("0200","0200"));
    else if (n=="wrong_gate") CHECK(!Shift::connects("0201","0202"));
    else if (n=="bad_town") CHECK(!Shift::connects("aa00","aa02"));
    else if (n=="short_town") CHECK(!Shift::connects("200","0202"));
    else if (n=="wrong_owner") CHECK(!Shift::begin(owner(),truck().slot+1));
    else if (n=="opening") CHECK(!book.open(contract(1,cash-1)));
    else if (n=="old_streak") CHECK(!book.open(contract(1,cash,nullptr,1)));
    else if (n=="active" || n=="no_order" || n=="unpaid" || n=="duplicate" || n=="same_seed" ||
             n=="cancel_post" || n=="cancel_clock" || n=="cancel_cash" || n=="cancel_licence" ||
             n=="cancel_use" || n=="cancel_retry" || n=="cancel_other" || n=="cancel_twice" ||
             n=="reset_tank" || n=="win" || n=="win_clock" || n=="win_cash" || n=="win_fuel" ||
             n=="win_repeat" || n=="next_load" || n=="next_town" || n=="next_wrong" || n=="win_quote" ||
             n=="second_win" || n=="second_clock" || n=="second_charge") {
        Cab c;
        if (n=="no_order") { c.load(); c.tick({},DepotAction::drop); CHECK(!book.close(c.d)); return true; }
        CHECK(book.open(c.d));
        if (n=="active") CHECK(book.active() && !book.ready());
        if (n=="duplicate") CHECK(!book.open(c.d));
        c.load();
        c.drive(12);
        if (n=="unpaid") CHECK(!book.close(c.d) && book.receipts().empty());
        if (n=="same_seed") {
            Cab other(contract(.7,cash,nullptr,0,"0101",77)); other.load(); other.tick({},DepotAction::drop);
            CHECK(!book.close(other.d) && book.active() && book.cash()==cash);
            return true;
        }
        if (n.substr(0,6)=="cancel" || n=="reset_tank") {
            c.press(Rescue{}); c.tick({},DepotAction::drop);
            CHECK(book.close(c.d) && book.receipts().size()==1);
            const auto& r=book.receipts()[0];
            if (n=="cancel_post") CHECK(!r.paid && r.reason=="forfeited" && r.freight<0);
            if (n=="cancel_clock") CHECK(book.company().now()==14);
            if (n=="cancel_cash") CHECK(book.cash()==cash+r.freight-r.expenses && r.expenses>0);
            if (n=="cancel_licence") CHECK(!book.company().roster().find(1)->licences.count() && !book.company().consecutive_wins());
            if (n=="cancel_use") CHECK(r.truck==c.d.vehicle_use()->condition() && r.truck.odometer_mm>0);
            if (n=="cancel_twice") CHECK(!book.close(c.d) && book.receipts().size()==1);
            if (n=="cancel_retry") CHECK(book.open(contract(1.,book.cash(),&r.truck)));
            if (n=="cancel_other") CHECK(!book.open(contract(1.,book.cash(),&r.truck,0,"0201")));
            if (n=="reset_tank") CHECK(!book.open(contract(1.,book.cash())));
        } else {
            c.drive(10000); CHECK(c.d.success() && book.close(c.d));
            const auto r=book.receipts().front();
            if (n=="win") CHECK(r.paid && r.place==1 && r.reason=="paid" && book.ready());
            if (n=="win_clock") CHECK(book.company().now()==r.ticks && r.ticks>0);
            if (n=="win_cash") CHECK(book.cash()==cash+r.freight && !r.expenses);
            if (n=="win_quote") CHECK(r.freight==c.d.transaction_micro() && r.balance==c.d.balance_micro());
            if (n=="win_fuel") CHECK(r.truck.fuel_ppb<700000000 && r.truck.odometer_mm>190000);
            if (n=="win_repeat") CHECK(!book.close(c.d));
            const auto wins=book.company().consecutive_wins();
            if (n=="next_wrong") CHECK(!book.open(contract(.7,book.cash(),&r.truck,wins)));
            Cab next(contract(.7,book.cash(),&r.truck,wins,"0201"));
            CHECK(book.open(next.d));
            if (n=="next_town") CHECK(next.d.order().from=="0201" && book.active());
            if (n=="next_load") CHECK(next.d.initial_condition()==book.company().condition());
            if (n.substr(0,6)=="second") {
                next.load(); next.drive(10000);
                CHECK(next.d.success() && book.close(next.d));
                const auto& b=book.receipts().back();
                if (n=="second_win") CHECK(book.receipts().size()==2 && b.truck.odometer_mm>r.truck.odometer_mm);
                if (n=="second_clock") CHECK(r.ticks+b.ticks==book.company().now());
                if (n=="second_charge") CHECK(b.opening==r.balance && book.cash()==cash+r.freight+b.freight);
            }
        }
    } else return false;
    return true;
}
bool tape_cases(Name n) {
    TripTape tape;
    Cab c;
    c.shop();
    c.press(R::toggle); c.press(K{A::open}); c.press(K{A::target,95}); c.press(K{A::pay});
    auto in=gas;
    if (n=="no_steps") return tape.save(1,2,c.desk,0).empty();
    if (n=="bad_steer") { in.steer=-1001; return !tape.sample(in,false); }
    if (n=="bad_throttle") { in.pedals.throttle=1001; return !tape.sample(in,false); }
    if (n=="bad_device") return !tape.device(sim::SkyAction::lightning);
    CHECK(tape.device(sim::SkyAction::low));
    for (int i=0;i<60;++i) CHECK(tape.sample(in,false));
    in.steer=-1000; in.horn=true; in.pedals={Selector::reverse,500,700};
    CHECK(tape.sample(in,true) && tape.device(sim::SkyAction::wiper));
    auto bytes=tape.save(1000,888,c.desk,1);
    auto read=[&]{ return TripTape::read({bytes.data(),bytes.size()}); };
    const auto value=read(); CHECK(value);
    if (n=="saved_clock") CHECK(value->ticks()==61 && value->visited()==1);
    else if (n=="saved_start") CHECK(value->start()==1000 && value->end()==888);
    else if (n=="rle") CHECK(value->runs().size()==2 && value->runs().front().count==60);
    else if (n=="saved_steer") CHECK(value->runs()[1].input.steer==-1000 && value->runs()[1].input.horn);
    else if (n=="saved_pedals") CHECK(value->runs()[1].input.pedals.throttle==500 && value->runs()[1].input.pedals.brake==700);
    else if (n=="saved_gear") CHECK(value->runs()[1].input.pedals.selector==Selector::reverse);
    else if (n=="saved_park") CHECK(value->runs()[1].parked && !value->runs()[0].parked);
    else if (n=="saved_keys") CHECK(value->commands().size()==4 && road_name(value->commands()[2].second)=="Level 95");
    else if (n=="saved_switches") CHECK(value->switches().size()==2 && value->switches()[1].first==61);
    else if (n=="saved_canonical") CHECK(value->save(1000,888,c.desk,1)==bytes);
    else if (n=="saved_extend") { auto next=*value; CHECK(next.sample(in,true) && next.runs()[1].count==2); }
    else if (n=="little_endian") CHECK(bytes[8]==232 && bytes[9]==3 && bytes[10]==0 && bytes[11]==0);
    else if (n=="truncated") { while (!bytes.empty()) { bytes.pop_back(); CHECK(!read()); } }
    else if (n=="trailing") { bytes.push_back(1); CHECK(!read()); }
    else if (n=="corrupt") { bytes[12]^=1; CHECK(!read()); }
    else if (n=="no_buffer") CHECK(!TripTape::read({nullptr,100}));
    else {
        const auto patch=[&](unsigned at,unsigned v){
            for (unsigned j=0;j<4;++j) bytes.at(at+j)=static_cast<std::uint8_t>(v>>(8*j));
        };
        if (n=="bad_header") patch(0,0);
        else if (n=="bad_version") patch(4,2);
        else if (n=="bad_ticks") patch(24,TripTape::max_ticks+1);
        else if (n=="bad_stops") patch(28,33);
        else if (n=="bad_runs") patch(32,0xffffffff);
        else if (n=="bad_keys") patch(36,4097);
        else if (n=="bad_switches") patch(40,0xffffffff);
        else if (n=="zero_count") patch(44,0);
        else if (n=="excess") patch(44,61);
        else if (n=="short_count") patch(44,59);
        else if (n=="reserved") patch(48,1u<<24);
        else if (n=="bad_gas") patch(48,1001);
        else if (n=="bad_selector") patch(48,3u<<20);
        else if (n=="bad_wheel") patch(52,2001);
        else if (n=="key_before") patch(68,0);
        else if (n=="key_after") patch(68,62);
        else if (n=="key_order") patch(80,1);
        else if (n=="key_type") patch(72,20);
        else if (n=="cb_value") patch(76,4);
        else if (n=="shop_value") patch(100,101);
        else if (n=="skip_wait") patch(96,32+static_cast<unsigned>(A::wait));
        else if (n=="switch_order") patch(116,62);
        else if (n=="switch_type") patch(120,50);
        else if (n=="switch_payload") patch(124,1);
        else return false;
        patch(static_cast<unsigned>(bytes.size()-4),detail::checksum({bytes.data(),bytes.size()-4}));
        CHECK(!read());
    }
    return true;
}

bool path(Name n) {
    const auto course=contract().route();
    auto route=freight_trail(course).value();
    auto data=sites();
    auto& p=data.sites.front();
    p.centre={100,12,0};
    if (n=="site_high") p.centre[2]=4;
    if (n=="site_far") p.centre[1]=100;
    if (n=="site_early") p.centre[0]=10;
    if (n=="site_end") p.centre[0]=190;
    if (n=="site_rotated") { p.c=0; p.s=1; }
    if (n=="site_small") p.half_x=2;
    if (n=="site_other") p.pump=false;
    const auto stop=approach(route,data,n=="site_name" ? "missing" : "yard",
                             n=="site_pay" ? K{A::pay} : K{A::target,100});
    if (n=="site_high" || n=="site_far" || n=="site_early" || n=="site_end" || n=="site_small" ||
        n=="site_other" || n=="site_name" || n=="site_pay") CHECK(!stop);
    else if (n=="site_near" || n=="site_rotated") {
        CHECK(stop && stop->site==0 && stop->at==50);
        const auto& q=route.path[50];
        CHECK(sim::in_station(p,{q.x,q.y,q.z}));
    } else if (n=="site_smooth") {
        for (std::size_t j=1;j<route.path.size();++j) CHECK(std::abs(route.path[j].y-route.path[j-1].y)<.5);
    } else if (n=="site_bounds") CHECK(!route.path.front().y && !route.path.back().y && route.length==205);
    else if (n=="rejoin") { sim::Cruise pilot; pilot.rejoin(170000); CHECK(pilot.progress()==85); }
    else if (n=="pilot_stop") {
        sim::Cruise pilot; pilot.rejoin(100000); auto t=start().state();
        t.x=route.path[50].x; t.y=route.path[50].y;
        CHECK(pilot.command(route,t,50).pedals.brake==1000 && pilot.command(route,t).pedals.throttle);
    } else return false;
    return true;
}

bool panel(Name n) {
    using namespace presentation;
    Scene scene;
    const auto b=append_road_panel(scene);
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    const auto aspect=n=="portrait" ? .75f : 16.f/9;
    auto f=follow(scene,rig,s,s,0,aspect,n=="bonnet");
    const auto has=[&](std::size_t i) {
        return std::any_of(f.frame.commands.begin(),f.frame.commands.end(),[&](const auto& c){return c.mesh==i;});
    };
    RoadReading r{-30000,123,55,7,4,9,6,n!="idle"};
    if (n=="large") r.cash=std::numeric_limits<std::int64_t>::min();
    if (n=="refund") r.amount=-1;
    show_road_panel(f,b,r,aspect);
    if (n=="idle") CHECK(has(b.base) && !has(b.base+2) && !has(b.title+7));
    else if (n=="debt") CHECK(has(b.base+1) && has(b.digits+33));
    else if (n=="refund") CHECK(has(b.base+3) && has(b.digits+151));
    else if (n=="large") CHECK(has(b.digits+9) && has(b.digits+79));
    else if (n=="title") CHECK(has(b.title+7) && !has(b.title+6));
    else if (n=="hint") CHECK(has(b.hint+4) && !has(b.hint+2));
    else if (n=="feedback") CHECK(has(b.reply+6) && !has(b.reply+5));
    else if (n=="timer") CHECK(has(b.role+9) && has(b.digits+175) && has(b.digits+185));
    else if (n=="portrait" || n=="bonnet") CHECK(has(b.base) && f.transforms[b.base][0]>0 && f.transforms[b.base][13]<1);
    else if (n=="unlit") {
        for (const auto& c:f.frame.commands) if (c.mesh>=b.base && c.mesh<b.end) CHECK(c.unlit);
    } else return false;
    return true;
}
bool test(Name n) {
    return input(n) || keys(n) || path(n) || workshop(n) || recovery(n) || pump(n) || ledger(n) || tape_cases(n) || panel(n);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,test); }
