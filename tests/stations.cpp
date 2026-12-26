#include "service_stand.hpp"

namespace {
using namespace service_stand;
using namespace reht2;
using namespace model;
using namespace session;
bool zone(std::string_view n) {
    Stand s;
    if (n=="outside") CHECK(s.at({})==R::unavailable && !s.v.site() && s.key(A::open)==R::unavailable);
    else if (n=="enter") CHECK(s.at()==R::ok && s.v.site()==0u && s.v.rate()==20);
    else if (n=="exit") { s.open(); CHECK(s.at({})==R::cancelled && s.v.phase()==P::outside); }
    else if (n=="rotated") CHECK(s.at({-1712,3950,3})==R::unavailable && s.at({-1720,3958,3})==R::ok);
    else if (n=="boundary") CHECK(s.at({-1727,3960,3})==R::ok && s.at({-1727.001,3960,3})==R::cancelled);
    else if (n=="opposite") CHECK(s.at({-1730,3950,3})==R::unavailable);
    else if (n=="height") CHECK(s.at({-1720,3950,8})==R::unavailable);
    else if (n=="moving" || n=="reverse") {
        CHECK(s.at(north,n=="moving" ? .5 : -.5)==R::ok && s.key(A::open)==R::moving);
        CHECK(s.at(north,.499)==R::ok && s.key(A::open)==R::ok);
    } else if (n=="stopped") { s.open(); CHECK(s.key(A::open)==R::unavailable); }
    else if (n=="moving_arcade") CHECK(s.automatic()==R::paid && s.u.fuel()==1);
    else if (n=="rate_north") CHECK(sim::pump_rate(north)==20);
    else if (n=="rate_south") CHECK(sim::pump_rate(south)==20);
    else if (n=="rate_step") CHECK(sim::pump_rate({-1520,3950,3})==21);
    else if (n=="rate_below") CHECK(sim::pump_rate({-1520.01,3950,3})==20);
    else return false;
    return true;
}
bool arcade(std::string_view n) {
    if (n=="auto_full" || n=="auto_5") {
        Stand s(n=="auto_full" ? 1 : .95);
        CHECK(s.automatic()==R::unchanged && !s.v.receipts());
    } else if (n=="auto_over") {
        Stand s(.949);
        CHECK(s.automatic()==R::paid && s.u.fuel()==1 && s.v.spent()==10*unit);
    } else if (n=="auto_zero" || n=="auto_one") {
        Stand s(.5,n=="auto_zero" ? 0 : unit);
        CHECK(s.automatic()==R::funds && !s.v.spent() && s.u.fuel()==.5);
    } else if (n=="auto_partial" || n=="auto_fraction") {
        Stand s(.5,11*unit+(n=="auto_fraction" ? unit/2 : 0));
        CHECK(s.automatic()==R::paid && s.v.spent()==11*unit);
        CHECK(s.u.fuel()==(n=="auto_fraction" ? .5575 : .555));
    } else if (n=="auto_exact") {
        Stand s(.5,100*unit);
        CHECK(s.automatic()==R::paid && s.v.spent()==s.money && s.u.fuel()==1);
    } else if (n=="auto_once" || n=="auto_return") {
        Stand s;
        CHECK(s.automatic()==R::paid && s.automatic()==R::unchanged && s.v.receipts()==1);
        CHECK(s.key(A::open)==R::unavailable);
        if (n=="auto_return") {
            s.u=*U::create(truck(),0);
            s.at({});
            CHECK(s.automatic()==R::paid && s.v.receipts()==2 && s.v.spent()==300*unit);
        }
    } else if (n=="auto_clean" || n=="auto_threshold" || n=="auto_wear" ||
               n=="auto_partial_wear" || n=="auto_broke") {
        Stand s(.5,n=="auto_partial_wear" ? 250*unit : n=="auto_broke" ? 0 : rich);
        auto c=s.u.condition();
        c.tyres_ppb-=n=="auto_clean" ? 0 : n=="auto_threshold" ? 10000000u : 100000000u;
        s.u=*U::resume(truck(),c);
        const auto result=s.automatic(south);
        if (n=="auto_clean" || n=="auto_threshold") CHECK(result==R::unchanged && !s.v.spent());
        else if (n=="auto_broke") CHECK(result==R::funds && s.u.condition()==c);
        else if (n=="auto_partial_wear") CHECK(s.v.spent()==250*unit && s.u.tyres()==.95);
        else CHECK(result==R::paid && s.v.spent()==500*unit && s.u.tyres()==1);
    } else return false;
    return true;
}
bool manual(std::string_view n) {
    Stand s(.5,n=="money_exact" || n=="money_far" ? 100*unit :
              n=="money_less" ? 99*unit : n=="floor" ? unit : rich);
    auto& v=s.v;
    if (n=="money_far") s.data.sites.front().centre={-1320,3950,3};
    s.open(s.data.sites.front().centre);
    if (n=="slider_low") CHECK(s.key(A::target,15)==R::ok && !v.quote() && s.key(A::pay)==R::unchanged);
    else if (n=="slider_high") CHECK(s.key(A::target,101)==R::unavailable && v.target()==50);
    else if (n=="slider_empty") CHECK(s.key(A::pay)==R::unchanged && !v.receipts());
    else if (n=="slider_half") CHECK(s.key(A::target,75)==R::ok && v.quote()==50*unit && v.requested()==25);
    else if (n=="wrong_menu") CHECK(s.key(A::option,0)==R::unavailable && s.key(A::repair,0)==R::unavailable);
    else {
        CHECK(s.key(A::target,100)==R::ok && v.requested()==50 && !v.spent());
        if (n=="cancel") { CHECK(s.key(A::cancel)==R::cancelled && s.u.fuel()==.5 && !v.quote()); return true; }
        if (n=="floor") { CHECK(s.key(A::pay)==R::funds && !v.spent() && !v.requested()); return true; }
        CHECK(s.key(A::pay)==R::ok && v.phase()==P::pumping && !v.spent());
        if (n=="money_less") {
            CHECK(v.requested()==48.5 && v.remaining()==582 && s.key(A::wait,582)==R::paid);
            CHECK(s.u.fuel()==.985 && v.spent()==97*unit);
            return true;
        }
        CHECK(v.remaining()==600 && s.key(A::wait,599)==R::ok && !v.spent() && s.u.fuel()==.5);
        if (n=="pumping") CHECK(v.remaining()==1 && v.dispensed()<50 && v.dispensed()>49);
        else if (n=="double_pay") CHECK(s.key(A::pay)==R::unavailable && v.remaining()==1 && !v.receipts());
        else if (n=="interrupt" || n=="leave" || n=="restart" || n=="adjacent") {
            if (n=="interrupt") CHECK(s.key(A::cancel)==R::cancelled);
            else if (n=="adjacent") CHECK(s.at(s.data.sites[2].centre)==R::ok && v.site()==2u);
            else CHECK(s.at({})==R::cancelled);
            CHECK(s.u.fuel()==.5 && !v.receipts() && !v.dispensed() && !v.spent() && !v.remaining());
            if (n=="restart") { s.open(); CHECK(s.key(A::target,60)==R::ok && v.requested()==10); }
        } else if (n=="finish" || n=="full" || n=="money_exact" || n=="money_far" || n=="repeat_wait") {
            CHECK(s.key(A::wait,n=="full" ? 600 : 1)==R::paid && s.u.fuel()==1 && v.receipts()==1);
            CHECK(v.spent()==(n=="money_far" ? 110 : 100)*unit);
            CHECK(s.key(A::wait,1)==R::unavailable && s.key(A::pay)==R::unavailable && v.receipts()==1);
        } else return false;
    }
    return true;
}
bool workshop(std::string_view n) {
    if (n.substr(0,4)=="buy_") {
        Stand s;
        const auto i=static_cast<unsigned>(std::stoul(std::string(n.substr(4))));
        s.buy(i);
        CHECK(s.v.spent()==(10+i)*unit && s.u.equipment().buttons()==(1u<<i) && s.v.receipts()==1);
        CHECK(s.key(A::pay)==R::unavailable && s.v.receipts()==1);
        const auto c=s.u.condition();
        CHECK(U::resume(truck(),c)->condition()==c);
    } else if (n.substr(0,4)=="job_") {
        const auto i=static_cast<unsigned>(n[4]-'0');
        Stand s;
        s.worn(100000000);
        s.open(south);
        CHECK(s.key(A::repair,i)==R::ok && s.v.repairs()==(1u<<i) && s.v.quote()==500*unit);
        CHECK(s.key(A::pay)==R::paid && s.v.spent()==500*unit);
        CHECK(s.u.tyres()==(i==6 ? 1 : .9) && s.u.brakes()==(i==3 ? 1 : .9));
        CHECK(s.u.heat()==(i==3 ? 0 : .9));
        const auto c=s.u.condition();
        CHECK(c.odometer_mm==12345678);
        constexpr unsigned assembly[]{0,1,2,4,5};
        for (unsigned j=0;j<5;++j) CHECK(c.damage_ppb[j]==(assembly[j]==i ? 0 : 100000000u));
    } else if (n=="clean" || n=="tiny" || n=="threshold") {
        Stand s;
        s.worn(n=="clean" ? 0 : n=="tiny" ? 9999999u : 10000000u);
        s.open(south);
        CHECK(s.key(A::all_repairs)==R::ok && s.v.quote()==(n=="threshold" ? 350 : 0)*unit);
        if (!s.v.quote()) CHECK(s.key(A::repair,3)==R::unavailable && s.key(A::pay)==R::unchanged);
    } else if (n.substr(0,7)=="repair_" || n=="all_repairs") {
        Stand s(.5,n=="repair_short" ? 3500*unit-1 : 3500*unit);
        s.worn(100000000);
        const auto start=s.u.condition();
        s.open(south);
        CHECK(s.key(A::all_repairs)==R::ok && s.v.repairs()==127 && s.v.quote()==3500*unit);
        if (n=="repair_toggle") CHECK(s.key(A::repair,2)==R::ok && s.v.quote()==3000*unit);
        else if (n=="repair_cancel") CHECK(s.key(A::cancel)==R::cancelled && s.u.condition()==start && !s.v.spent());
        else if (n=="repair_short") CHECK(s.key(A::pay)==R::funds && !s.v.spent() && s.u.condition()==start);
        else if (n=="repair_left") {
            CHECK(s.key(A::repair,6)==R::ok && s.key(A::pay)==R::paid && s.u.brakes()==1 && s.u.tyres()==.9);
        } else {
            CHECK(s.key(A::pay)==R::paid && s.v.spent()==s.money && s.u.heat()==0 && s.u.tyres()==1);
            CHECK(!s.u.condition().extended() && s.u.condition().odometer_mm==start.odometer_mm);
        }
    } else if (n.substr(0,6)=="option") {
        Stand s(.5,n=="options_short" ? 10*unit-1 : rich,
                n=="option_refund" ? 1u : n=="option_replace" ? highway : 0u);
        if (n=="options_none") s.data.sites[1].available=0;
        s.open(south);
        if (n=="options_none") CHECK(s.key(A::option,0)==R::unavailable && !s.v.quote());
        else if (n=="options_all") {
            CHECK(s.key(A::all_options)==R::ok && s.v.options()==(option_mask^offroad));
            CHECK(s.v.quote()==(19*19-20)*unit && s.key(A::pay)==R::paid);
        } else if (n=="option_replace") {
            CHECK(s.key(A::option,10)==R::ok && s.v.options()==offroad && s.v.quote()==unit);
            CHECK(s.key(A::pay)==R::paid && s.u.equipment().buttons()==offroad);
            Stand another(.5,rich,highway);
            another.data.sites[1].available=offroad;
            another.buy(10);
            CHECK(another.v.spent()==21*unit);
        } else {
            CHECK(s.key(A::option,0)==R::ok);
            if (n=="options_cancel") CHECK(s.key(A::cancel)==R::cancelled && !s.u.equipment().buttons());
            else if (n=="option_toggle") CHECK(s.key(A::option,0)==R::ok && s.key(A::pay)==R::unchanged);
            else if (n=="option_refund") CHECK(s.key(A::pay)==R::paid && s.v.spent()==-10*unit);
            else CHECK(s.key(A::pay)==R::funds && !s.v.spent() && !s.u.equipment().buttons());
        }
    } else return false;
    return true;
}
bool parts(std::string_view n) {
    Stand s;
    if (n=="tank_on") { s.buy(11); CHECK(s.u.capacity()==200 && s.u.fuel()==.25); }
    else if (n=="tank_off") { Stand b(.9,rich,1<<11); b.buy(11); CHECK(b.u.capacity()==100 && b.u.fuel()==1); }
    else if (n=="oil" || n=="tank_burn" || n=="highway" || n=="offroad" || n=="vents" || n=="pads") {
        s.buy(n=="tank_burn" ? 11 : n=="oil" ? 7 : n=="highway" ? 9 : n=="offroad" ? 10 : 1);
        DriveState d{};
        d.rpm=1800;
        d.speed_m_s=12;
        auto plain=*U::create(truck());
        for (auto u:{&plain,&s.u}) CHECK(u->step(d,{Selector::drive,1000,700},60));
        if (n=="oil") CHECK(std::abs(s.u.used_l()/plain.used_l()-.8)<1e-10);
        else if (n=="tank_burn") CHECK(s.u.used_l()==plain.used_l());
        else if (n=="pads") CHECK(s.u.brakes()>plain.brakes());
        else if (n=="vents") CHECK(s.u.heat()<plain.heat());
        else CHECK(s.u.tyres()==.999 && plain.tyres()==.998 && s.u.equipment().durable_tyres);
    } else if (n=="forced" || n=="power_drive" || n=="combined" || n=="engine_brake" || n=="neutral") {
        const bool drag=n=="engine_brake" || n=="neutral";
        s.open(south);
        CHECK(s.key(A::option,drag ? 2 : 6)==R::ok);
        if (n=="combined") CHECK(s.key(A::option,7)==R::ok);
        CHECK(s.key(A::pay)==R::paid);
        auto a=*sim::initial_drive(truck(),{},10000),b=a,c=a;
        const DriverInput input{n=="neutral" ? Selector::neutral : Selector::drive,drag ? 0u : 500u,drag ? 100u : 0u};
        CHECK(sim::step_loaded(truck(),{},input,{},a));
        CHECK(sim::step_loaded(truck(),{},input,s.u.equipment().load(0),b));
        CHECK(sim::step_loaded(truck(),{},input,{0,false,true},c));
        if (n=="neutral") CHECK(a.speed_m_s==b.speed_m_s);
        else if (drag) CHECK(a.speed_m_s>b.speed_m_s);
        else if (n=="combined") CHECK(b.speed_m_s>c.speed_m_s && c.speed_m_s>a.speed_m_s);
        else CHECK(b.speed_m_s>a.speed_m_s && b.speed_m_s==c.speed_m_s);
    } else return false;
    return true;
}
bool files(std::string_view n) {
    if (n=="legacy") {
        const sim::Equipment e{true,true,true,true};
        CHECK(e.valid() && e.flags()==15 && sim::Equipment::from_buttons(e.buttons())->flags()==15);
    } else if (n=="flags") {
        for (auto mask:{option_mask^highway,option_mask^offroad}) {
            const auto o=sim::Equipment::from_buttons(mask);
            CHECK(o && o->buttons()==mask && o->valid() && o->flags()==15);
        }
    } else if (n=="unknown") CHECK(!sim::Equipment::from_buttons(1<<19));
    else if (n=="tyres_bad") CHECK(!sim::Equipment::from_buttons(tyre_pair));
    else if (n=="damage_bad") {
        C c; c.damage_ppb[1]=C::full+1; CHECK(!U::resume(truck(),c));
    } else if (n=="keys") {
        for (auto k:{"Open","Full","Level 0","Option 18","Repair 6","All","AllRepairs","Pay","Wait 1","Cancel"})
            CHECK(shop_key(k));
    } else if (n=="invalid_key") {
        for (auto k:{"","pay","Level 101","Option 19","Repair 7","Wait 0","Wait -2","Level 1x","Option 4294967296"})
            CHECK(!shop_key(k));
    } else if (n=="truncated_table") {
        std::string t="((PR_ABS (\"\" 0) (\"\" 42))";
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_shop("p",
            {reinterpret_cast<const std::uint8_t*>(t.data()),t.size()})));
    } else if (n=="invalid_stock" || n=="duplicate_stock" || n=="version_stock") {
        std::string t=n=="invalid_stock" ? "(RHTS1 1 (a 1 524288))" :
                      n=="duplicate_stock" ? "(RHTS1 1 (a 1 2)(a 1 3))" : "(RHTS2 1 (a 1 3))";
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_stock("s",
            {reinterpret_cast<const std::uint8_t*>(t.data()),t.size()})));
    } else return false;
    return true;
}
bool drive(std::string_view n) {
    if (n.substr(0,5)!="trip_") return false;
    auto g=trip();
    auto data=catalog();
    const bool arcade_mode=n=="trip_arcade";
    const bool station=arcade_mode || n=="trip_pump" || n=="trip_cancel";
    data.sites[station ? 0 : 1].centre={};
    CHECK(g.enable_race({},{}));
    CHECK(!g.enable_stations(data,M::manual));
    C c;
    c.fuel_ppb=900000000;
    c.damage_ppb[2]=250000000;
    CHECK(g.resume_fuel(c));
    CHECK(g.enable_stations(data,arcade_mode ? M::arcade : M::manual));
    CHECK(!g.enable_stations(data,M::manual) && g.shop({})==R::unavailable);
    RoadField field;
    field.to=g.route().to;
    field.goal=g.route().marks.back().xyz;
    RoadLink link;
    link.high=field.goal;
    link.marks={{{},0},{field.goal,200}};
    link.front.remaining=-1;
    link.back.factor=1;
    field.links.push_back(link);
    CHECK(g.enable_navigation(field,true) && !g.navigating());
    g.step(DepotAction::load);
    g.step(DepotAction::none,DriveKey::release);
    const auto& v=g.stations()->visit();
    if (arcade_mode) {
        CHECK(v.receipts()==1 && g.vehicle_use()->fuel()==1 && g.balance_micro()==rich-20*unit);
        return true;
    }
    CHECK(g.shop({A::open})==R::ok && !g.rescue());
    if (station) {
        CHECK(g.shop({A::target,100})==R::ok && g.shop({A::pay})==R::ok);
        CHECK(g.shop({A::wait,1000})==R::unavailable);
        g.step(DepotAction::none,DriveKey::release);
        CHECK(v.remaining()>0 && !g.service_spent_micro());
        if (n=="trip_cancel") {
            CHECK(g.shop({A::cancel})==R::cancelled && !g.service_spent_micro());
            return true;
        }
        const auto ticks=v.remaining();
        CHECK(ticks<130);
        for (unsigned i=0;i<ticks;++i) g.step(DepotAction::none,DriveKey::release);
        CHECK(v.receipts()==1 && g.vehicle_use()->fuel()==1 && g.balance_micro()==rich-v.spent());
        return true;
    }
    CHECK(g.shop({A::option,17})==R::ok && g.shop({A::option,6})==R::ok && !g.navigating());
    CHECK(g.shop({A::pay})==R::paid && g.navigating() && g.balance_micro()==rich-43*unit);
    if (n=="trip_gps") { CHECK(g.guidance()); return true; }
    if (n=="trip_shop") { CHECK(g.vehicle_use()->equipment().load(0).forced_engine); return true; }
    while (!g.finished() && g.state().tick<12000) g.step();
    CHECK(g.success());
    auto company=*Employment::after(g);
    constexpr CompanyInputs inputs{11,22,33,44};
    sim::Market::Fleet fleet(1);
    fleet[0].kind=VehicleKind::lorry;
    fleet[0].trucker=true;
    fleet[0].price=100;
    auto bytes=company.save(inputs);
    CHECK(!bytes.empty() && bytes.at(4)==6 && valid_company_file({bytes.data(),bytes.size()}));
    if (n=="trip_corrupt") {
        bytes.at(bytes.size()-4-36-20-4+3)=128; // unknown equipment bit
        const auto hash=session::detail::checksum({bytes.data(),bytes.size()-4});
        for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=static_cast<std::uint8_t>(hash>>(8*i));
        CHECK(valid_company_file({bytes.data(),bytes.size()}));
        CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({bytes.data(),bytes.size()},inputs,fleet)));
    } else {
        const auto loaded=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},inputs,fleet));
        CHECK(loaded.save(inputs)==bytes && loaded.condition()==g.vehicle_use()->condition());
        CHECK(loaded.roster().find(Employment::player)->cash==g.balance_micro());
    }
    return true;
}
bool run(std::string_view n) {
    return zone(n) || arcade(n) || workshop(n) || parts(n) || files(n) || drive(n) || manual(n);
}
}
int main(int argc,char** argv) { return atomic_main(argc,argv,run); }
