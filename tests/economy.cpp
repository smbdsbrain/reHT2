#include "firm_stand.hpp"

#include <algorithm>
#include <map>

namespace {
using namespace firm_stand;
constexpr std::uint64_t period=Companies::period_mm;
constexpr auto end_tick=std::numeric_limits<std::uint64_t>::max();

Employment reload(const Employment& e,const Fleet& f) {
    auto data=e.save({});
    CHECK(!data.empty());
    auto copy=std::get<Employment>(Employment::load({data.data(),data.size()},{},f,sites()));
    CHECK(copy.save({})==data);
    return copy;
}

bool debt(Name n) {
    if (n.substr(0,5)!="debt_") return false;
    auto f=fleet();
    auto g=Employment::start(f[0],0).value();
    const auto& clock=g.debt();
    CHECK(clock.delay==960 && clock.checks.empty() && !clock.bankrupt);
    if (n=="debt_zero") {
        CHECK(g.post(0) && g.wait(2000,f) && clock.checks.empty() && !clock.bankrupt);
    } else if (n=="debt_healthy") {
        CHECK(g.post(100) && g.post(-100) && clock.checks.empty());
    } else if (n=="debt_high") {
        CHECK(g.post(high) && !g.post(1) && owner(g).cash==high && clock.checks.empty());
    } else if (n=="debt_time") {
        CHECK(g.wait(end_tick-960,f) && !g.post(-1) && owner(g).cash==0 && !g.wait(961,f));
    } else if (n=="debt_tickmax") {
        CHECK(g.wait(end_tick-961,f) && g.post(-1) && g.wait(961,f) && clock.bankrupt);
    } else if (n=="debt_start") {
        auto other=Employment::start(f[0],-1).value();
        CHECK(other.debt().checks.front()==960 && reload(other,f).debt().checks.size()==1);
    } else if (n=="debt_low") {
        CHECK(g.post(low) && !g.post(-1) && owner(g).cash==low && clock.checks.size()==1);
    } else {
        CHECK(g.wait(17,f) && g.post(-100) && clock.checks.front()==977);
        if (n=="debt_same") {
            CHECK(g.post(-5) && g.post(-1) && clock.checks.size()==1);
        } else if (n=="debt_second" || n=="debt_covered") {
            CHECK(g.wait(60,f) && g.post(-1) && clock.checks.size()==2 && g.post(101));
            CHECK(g.wait(901,f) && clock.checks.size()==1 && clock.checks.front()==1037);
            if (n=="debt_second") CHECK(g.post(-1) && g.wait(60,f) && clock.bankrupt && g.now()==1038);
            else CHECK(g.wait(60,f) && !clock.bankrupt && clock.checks.empty());
        } else if (n=="debt_early") {
            CHECK(g.wait(959,f) && !clock.bankrupt && g.post(100) && g.wait(2,f) && clock.checks.empty());
        } else if (n=="debt_deadline") {
            CHECK(g.wait(960,f) && !clock.bankrupt && owner(g).cash==-100 && clock.checks.front()==977);
        } else if (n=="debt_equal") {
            CHECK(g.wait(960,f) && g.post(100) && g.wait(1,f) && !clock.bankrupt && clock.checks.empty());
        } else if (n=="debt_over") {
            CHECK(g.wait(960,f) && g.post(101) && g.wait(10,f) && owner(g).cash==1 && !clock.bankrupt);
        } else if (n=="debt_short") {
            CHECK(g.wait(960,f) && g.post(99) && g.wait(1,f) && clock.bankrupt);
        } else if (n=="debt_repeat") {
            CHECK(g.post(102) && g.wait(400,f) && g.post(-3) && g.wait(561,f) && clock.bankrupt);
        } else if (n=="debt_sweep") {
            for (unsigned i=0;i<960;++i) CHECK(g.wait(1,f) && g.post(-1));
            CHECK(clock.checks.size()==961 && reload(g,f).debt().checks.size()==961);
            CHECK(g.post(1060) && g.wait(961,f) && clock.checks.empty() && !clock.bankrupt);
        } else if (n=="debt_load") {
            CHECK(g.wait(959,f));
            auto other=reload(g,f);
            CHECK(other.wait(1,f) && !other.debt().bankrupt && other.wait(1,f) && other.debt().bankrupt);
        } else if (n=="debt_late" || n=="debt_post" || n=="debt_nohire" || n=="debt_noevent" ||
                   n=="debt_elapsed" || n=="debt_frozen" || n=="debt_nosale") {
            CHECK(g.wait(5000,f) && clock.bankrupt && clock.checks.empty());
            if (n=="debt_late") CHECK(g.now()==978 && !g.wait(1,f));
            if (n=="debt_post") CHECK(!g.post(200) && owner(g).cash==-100);
            if (n=="debt_nohire") CHECK(!g.invite(2,{f[1],fee}) && g.hire(2)==HireStatus::busy);
            if (n=="debt_noevent") CHECK(!g.update_standings(f) && !g.champion());
            if (n=="debt_elapsed") CHECK(!g.wait(0,f) && !g.open_competition(f,1));
            if (n=="debt_frozen") CHECK(reload(g,f).debt().bankrupt && !reload(g,f).post(100));
            if (n=="debt_nosale") CHECK(g.deal({},f,{Deal::trade,1})==DealStatus::unavailable);
        } else return false;
    }
    return true;
}

Companies signed_contract(Money balance=capital,Money quote=fee,bool indexed=true) {
    Companies c;
    Licences licenses;
    CHECK(licenses.grant(0,10));
    CHECK(c.add(1,balance,{},licenses) && c.add(2,0,{fleet()[1],quote,0,0,indexed}));
    CHECK(c.hire(1,2,1)==HireStatus::hired);
    return c;
}

bool wages(Name n) {
    if (n.substr(0,5)!="wage_") return false;
    auto c=signed_contract();
    auto& a=*c.find(1);
    auto& b=*c.find(2);
    const auto initial=a.cash;
    CHECK(b.credit==std::uint64_t{fee}*period);
    if (n=="wage_idle") CHECK(c.travel(2,0,fee*3).paid==0 && b.used_mm==0);
    else if (n=="wage_fraction") {
        CHECK(c.travel(2,1,1).paid==0 && b.credit==period*fee-1);
        CHECK(c.travel(2,period,fee).paid==fee && b.credit==period*fee-1);
    } else if (n=="wage_split") {
        auto other=c;
        for (auto k:{1u,17u,21991u,8000003u,40999999u}) {
            CHECK(c.travel(2,k,fee+3).status==WorkStatus::active);
            for (unsigned j=0;j<7;++j) CHECK(other.travel(2,k/7+(j<k%7),fee+3).status==WorkStatus::active);
        }
        CHECK(a.cash==other.find(1)->cash && b.credit==other.find(2)->credit && b.cash==other.find(2)->cash);
    } else if (n=="wage_early") CHECK(!c.travel(2,period/2-1,2*fee).paid && b.credit==2*fee);
    else if (n=="wage_exact") CHECK(!c.travel(2,period/2,2*fee).paid && !b.credit);
    else if (n=="wage_rise") {
        CHECK(c.travel(2,period/2+1,2*fee).paid==2*fee && a.cash==initial-2*fee);
        CHECK(b.terms.fee==2*fee && b.credit==2*fee*(period-1) && b.used_mm==1);
    } else if (n=="wage_fall") {
        CHECK(!c.travel(2,period*2,fee/2).paid && !b.credit);
        CHECK(c.travel(2,1,fee/2).paid==fee/2 && b.credit==(period-1)*(fee/2));
    } else if (n=="wage_mixed") {
        CHECK(!c.travel(2,period/4,fee).paid && !c.travel(2,period/4,3*fee).paid && !b.credit);
        CHECK(c.travel(2,1,5*fee).paid==5*fee && b.used_mm==1);
    } else if (n=="wage_many") {
        const auto r=c.travel(2,period*3+1,2*fee);
        CHECK(r.renewals==3 && r.paid==6*fee && b.credit==fee*(period-2));
    } else if (n=="wage_fixed") {
        auto fixed=signed_contract(capital,fee,false);
        CHECK(fixed.travel(2,period+1,2*fee).paid==fee && !fixed.find(2)->credit);
    } else if (n=="wage_noquote") CHECK(c.travel(2,1,0).status==WorkStatus::inactive && a.cash==initial);
    else if (n=="wage_bad") CHECK(c.travel(2,1,-1).status==WorkStatus::inactive && b.used_mm==0);
    else if (n=="wage_limit") CHECK(c.travel(2,1,high).status==WorkStatus::overflow && a.cash==initial);
    else if (n=="wage_full") {
        auto full=signed_contract(asset+3*fee);
        CHECK(full.travel(2,period/2+1,2*fee).status==WorkStatus::active && full.find(1)->cash==0);
    } else if (n=="wage_lacking") {
        auto shortfall=signed_contract(asset+3*fee-1);
        const auto r=shortfall.travel(2,period/2+1,2*fee);
        CHECK(r.status==WorkStatus::left && r.returned==asset && shortfall.find(1)->cash==asset+2*fee-1);
    } else if (n=="wage_huge") {
        auto full=signed_contract(asset+4*fee);
        const auto r=full.travel(2,end_tick,fee);
        CHECK(r.status==WorkStatus::left && r.renewals==3 && full.find(2)->cash==4*fee);
    } else if (n=="wage_refund") {
        CHECK(c.travel(2,period,3*fee).paid==3*fee && c.release(1,2).returned==asset && !b.credit);
    } else if (n=="wage_operate") {
        const auto r=c.travel(2,1,fee,300);
        CHECK(r.expense==300 && a.cash==initial-300 && b.cash==asset+fee && b.employer==1);
    } else if (n=="wage_empty" || n=="wage_debt") {
        auto full=signed_contract(asset+fee+1);
        const auto r=full.travel(2,1,fee,n=="wage_empty" ? 1 : 2);
        if (n=="wage_empty") CHECK(r.status==WorkStatus::active && full.find(1)->cash==0);
        else CHECK(r.status==WorkStatus::left && r.returned==asset && full.find(1)->cash==asset-1);
    } else if (n=="wage_twice") {
        CHECK(c.travel(2,period+1,fee,1).paid==fee && a.cash==initial-fee-1);
        CHECK(c.travel(2,period,fee/2,1).paid==0 && a.cash==initial-fee-2);
    } else if (n=="wage_solvency") {
        CHECK(c.post(1,-initial) && c.post(1,low));
        CHECK(c.travel(2,1,fee,1).status==WorkStatus::overflow && a.cash==low && b.credit==period*fee);
    } else if (n=="wage_absent") CHECK(c.travel(55,1,fee).status==WorkStatus::inactive && !c.post(55,1));
    else if (n=="wage_quote") CHECK(!c.quote(2,100) && !c.quote(55,12) && !c.quote(1,0));
    else return false;
    return true;
}

bool expense(Name n) {
    if (n.substr(0,5)!="cost_") return false;
    if (n=="cost_zero") CHECK(operating_cost(2,0,false)==0);
    else if (n=="cost_stopped") CHECK(operating_cost(0,100,false)==0);
    else if (n=="cost_owner") CHECK(operating_cost(3.125,100,true)==6250);
    else if (n=="cost_private") CHECK(operating_cost(3.125,100,false)==625000);
    else if (n=="cost_distance") CHECK(!operating_cost(3,-1,false));
    else if (n=="cost_bad") CHECK(!operating_cost(-3,100,true));
    else if (n=="cost_nan") CHECK(!operating_cost(std::numeric_limits<double>::quiet_NaN(),10,false));
    else if (n=="cost_huge") CHECK(!operating_cost(1e101,1e99,true));
    else if (n=="cost_fraction") CHECK(operating_cost(1,.125,true)==3);
    else if (n=="cost_infinity") CHECK(!operating_cost(1,std::numeric_limits<double>::infinity(),false));
    else return false;
    return true;
}

constexpr auto first_period=Competition::growth/30;
bool rivals(Name n) {
    if (n.substr(0,3)!="ai_") return false;
    auto f=fleet(50);
    for (auto& v:f) v.ai_cost_factor=2;
    auto game=Employment::start(f[0],capital).value();
    auto table=game.table(f).value();
    auto pool=game.carriers(f);
    Competition world;
    CHECK(world.open(f,first_period,42));
    const auto& accounts=world.firms;
    const auto at=first_period;
    const auto result=[&](DriverId id=2){return *accounts.find(id);};
    CHECK(result().cash==Competition::starting_cash);
    if (n=="ai_fleet") CHECK(accounts.accounts().size()==50 && result(51).terms.vehicle.id==49);
    else if (n=="ai_limit") CHECK(world.allowance(0)==0 && world.allowance(at-1)==0 && world.allowance(at)==1);
    else if (n=="ai_full") CHECK(world.allowance(Competition::growth)==30 && world.allowance(end_tick)==30);
    else if (n=="ai_half") CHECK(world.allowance(Competition::growth/2)==15);
    else if (n=="ai_reopen") CHECK(!world.open(f,0,1) && world.seed==42);
    else if (n=="ai_bad_time") CHECK(!world.advance(end_tick,pool,table,0) && world.next==at);
    else if (n=="ai_idle") CHECK(world.advance(at+500000,pool,table,0) && !world.logos() && world.seed==42);
    else if (n=="ai_bad_id") CHECK(!world.post_leg({1,at,1,1,true,at+1},table));
    else if (n=="ai_bad_prize") CHECK(!world.post_leg({2,at,1,1,false,at+1},table));
    else if (n=="ai_bad_clock") CHECK(!world.post_leg({2,at,1,1,true,at},table));
    else if (n=="ai_bad_road") CHECK(!world.post_leg({2,at,-1,1,true,at+1},table));
    else if (n=="ai_overflow") {
        CHECK(!world.post_leg({2,at,100,high,true,at+1},table) && result().cash==Competition::starting_cash);
    } else if (n=="ai_drive") {
        CHECK(world.post_leg({2,at,100,0,false,0},table));
        CHECK(result().cash==Competition::starting_cash-400000 && !result().licences.count());
    } else if (n=="ai_loss") {
        CHECK(world.post_leg({2,at,100,-asset,false,0},table));
        CHECK(result().cash==Competition::starting_cash-asset-400000 && world.wins.empty());
    } else if (n=="ai_grants" || n=="ai_reset") {
        for (unsigned i=1;i<=8;++i) CHECK(world.post_leg({2,at+i,10,1,true,at+100},table));
        CHECK(result().licences.count()==15 && world.wins.at(2)==8);
        if (n=="ai_reset") {
            CHECK(world.post_leg({2,at+9,0,0,true,0},table));
            CHECK(world.wins.empty() && result().licences.count()==15);
        }
    } else if (n=="ai_growth") {
        Competition fresh;
        CHECK(fresh.open(f,0,42) && fresh.post_leg({2,0,0,1,true,at+20000},table));
        CHECK(fresh.advance(at,pool,table,0) && !fresh.logos());
        CHECK(fresh.advance(at+Competition::interval,pool,table,0) && fresh.logos());
    } else {
        const auto grant=n=="ai_expire" ? at+1 : at+10000;
        const Money initial=Competition::starting_cash+asset-400000;
        CHECK(world.post_leg({2,at,100,asset,true,grant},table));
        if (n=="ai_prize") {
            CHECK(result().cash==initial && result().licences.first()==grant && world.wins.at(2)==1);
            return true;
        }
        if (n=="ai_rich" || n=="ai_tie") CHECK(world.post_leg({3,at,100,asset+(n=="ai_rich"),true,grant},table));
        if (n=="ai_broke") CHECK(world.firms.post(2,1-initial));
        if (n=="ai_working") pool[0].occupied=true;
        if (n=="ai_parked") pool[34].occupied=true;
        if (n=="ai_staff") {pool[0].account=75;pool[0].employer=1;}
        if (n=="ai_expire") ++world.next;
        if (n=="ai_threshold") CHECK(world.advance(at,pool,table,0) && !world.logos());
        CHECK(world.advance(at+2,pool,table,n=="ai_logo" ? 1u : 0u));
        if (n=="ai_expire") CHECK(!world.logos() && !result().licences.count());
        else if (n=="ai_working" || n=="ai_staff" || n=="ai_broke") CHECK(!world.logos() && result().licences.count()==1);
        else if (n=="ai_rich") CHECK(result(3).logo==1 && !result().logo);
        else if (n=="ai_tie" || n=="ai_threshold") CHECK(result().logo==1 && !result(3).logo);
        else if (n=="ai_logo") CHECK(result().logo==2 && world.logos()==4);
        else if (n=="ai_parked") CHECK(!result(36).employer && accounts.employees(2)==1);
        else {
            CHECK(accounts.employees(2)==1 && result(36).employer==2 && !result().licences.count());
            const auto advance=table.advance(f[19]).value();
            if (n=="ai_choice") CHECK(world.seed==1959296684u && result(36).terms.vehicle.id==19);
            else if (n=="ai_both") {
                CHECK(result().cash==initial-asset-advance && result(36).cash==Competition::starting_cash+asset+advance);
                CHECK(result(36).credit==static_cast<std::uint64_t>(advance)*period);
            } else if (n=="ai_owner") {
                CHECK(world.post_leg({36,at+2,100,fee,true,0},table));
                CHECK(result().cash==initial-asset-advance+fee-4000);
                CHECK(result(36).cash==Competition::starting_cash+asset+advance);
            } else if (n=="ai_pay") {
                CHECK(world.post_leg({36,at+2,10001,fee,true,0},table));
                CHECK(result().cash==initial-asset-2*advance+fee-400040);
                CHECK(result(36).cash==Competition::starting_cash+asset+2*advance);
            } else if (n=="ai_standings") {
                world.assign(pool);
                pool.push_back({1,0});
                auto ranks=standings(f,pool).value();
                CHECK(ranks.leaders.size()==50 && ranks.share(2)==2./51 && ranks.share(36)==0);
            } else if (n=="ai_busy") {
                CHECK(world.owns(0) && world.owns(19) && !world.owns(1));
            } else if (n=="ai_one") {
                CHECK(world.post_leg({3,at+2,0,asset,true,at+50000},table));
                CHECK(world.advance(at+5000,pool,table,0) && !result(3).logo && result(3).licences.count()==1);
            } else if (n=="ai_shortage") {
                for (auto& c:pool) c.occupied=true;
                const auto before=result().cash;
                CHECK(world.advance(at+5000,pool,table,0) && !world.logos() && world.threshold==6);
                CHECK(result().cash==before && !result(36).employer);
            } else if (n=="ai_replay") {
                auto copy=world;
                CHECK(world.advance(at+10000,pool,table,0));
                for (unsigned i=1;i<=10;++i) CHECK(copy.advance(at+i*1000,pool,table,0));
                CHECK(copy.next==world.next && copy.seed==world.seed && copy.logos()==world.logos());
            } else return false;
        }
    }
    return true;
}

void finish(Delivery& d) {
    d.step(DepotAction::load);
    while (!d.finished() && d.state().tick<14000) d.step();
    CHECK(d.success());
}

Employment career(const Fleet& f,const VehicleSpec& player,const VehicleSpec& rival,const Product& goods,
                   DriverId id,std::uint32_t variant,std::uint64_t delay=0, std::uint32_t seed=42) {
    auto g=Employment::start(f[0],capital).value();
    CHECK(g.open_competition(f,seed));
    CHECK(g.wait(delay,f));
    std::vector<Entrant> grid{{rival,1,Location{147,0,0},{},variant,id}};
    auto road=job(player,owner(g).cash,0,goods,&grid);
    finish(road);
    CHECK(road.place()==2 && road.race()->drivers()[0].finish && road.race()->drivers()[0].career_metres>0);
    CHECK(g.receive(road,&f));
    return g;
}

bool session_cases(Name n) {
    if (n.substr(0,4)!="run_") return false;
    auto f=fleet(50);
    for (auto& v:f) v.ai_cost_factor=2;
    auto g=Employment::start(f[0],capital).value();
    const auto truck=service_stand::truck();
    if (n=="run_income" || n=="run_chase" || n=="run_start" || n=="run_held" || n=="run_share") {
        auto after=career(f,truck,truck,item,2,0,n=="run_income" ? 0 : first_period);
        auto copy=reload(after,f);
        const auto& w=*copy.competition();
        CHECK(w.wins.at(2)==1);
        if (n=="run_income") CHECK(w.firms.find(2)->cash>Competition::starting_cash && w.firms.find(2)->licences.count());
        else {
            CHECK(copy.wait(Competition::interval,f));
            CHECK(copy.competition()->firms.employees(2)==1);
            if (n=="run_chase") CHECK(copy.table(f)->leaders.size()==50 && reload(copy,f).competition()->logos()==2);
            if (n=="run_share") CHECK(copy.table(f)->share(2)==2./51);
            if (n=="run_start") CHECK(!copy.open_competition(f,42));
            if (n=="run_held") {
                CHECK(copy.invite(2,{f[19],fee}));
                CHECK(copy.hire(2)==HireStatus::busy);
            }
        }
        return true;
    }
    earn(g,truck);
    const auto rate=g.table(f)->advance(f[1]).value();
    CHECK(g.invite(2,{f[1],rate,0,0,true}) && g.hire(2)==HireStatus::hired);
    if (n=="run_refund" || n=="run_insolvent") {
        CHECK(g.post((n=="run_refund" ? -asset : -asset-1)-owner(g).cash));
        CHECK(g.wait(960,f) && g.dismiss(2).returned==asset && g.wait(1,f));
        CHECK(g.debt().bankrupt==(n=="run_insolvent"));
        CHECK(reload(g,f).debt().bankrupt==g.debt().bankrupt);
        return true;
    }
    auto copy=reload(g,f);
    CHECK(copy.roster().find(2)->terms.indexed && copy.roster().find(2)->credit==static_cast<std::uint64_t>(rate)*period);
    const auto current=copy.table(f)->advance(f[1]).value();
    CHECK(current>rate);
    auto road=job(truck,0,0,item);
    auto driver=road.order();
    auto use=std::get<Delivery>(Delivery::create(driver,road.route(),truck));
    CHECK(use.enable_race({},{}));
    if (n=="run_invalid") CHECK(!copy.work(2,use));
    else {
        const auto before=owner(copy).cash;
        const auto result=copy.work(2,use,nullptr,&f);
        CHECK(result && result->delivered && result->distance_mm>0 && result->expenses>0);
        const auto* a=copy.roster().find(2);
        if (n=="run_balance") CHECK(owner(copy).cash==before+result->transaction-result->expenses);
        else if (n=="run_credit") CHECK(a->credit==static_cast<std::uint64_t>(rate)*period-static_cast<std::uint64_t>(current)*result->distance_mm);
        else if (n=="run_workload") CHECK(reload(copy,f).roster().find(2)->credit==a->credit);
        else if (n=="run_clock") CHECK(copy.now()==g.now()+result->ticks);
        else if (n=="run_rate") CHECK(a->credit/static_cast<std::uint64_t>(current)<period-result->distance_mm);
        else if (n=="run_cost") CHECK(result->expenses==std::llround(static_cast<double>(result->distance_mm)*.04));
        else return false;
    }
    return true;
}

bool snapshot(Name n) {
    if (n.substr(0,4)!="rhc_") return false;
    auto f=fleet(50);
    auto g=Employment::start(f[0],capital).value();
    CHECK(g.open_competition(f,42));
    auto data=g.save({});
    CHECK(data[4]==10 && data[12]==2);
    const auto put=[&](unsigned pos,std::uint32_t value){
        for (unsigned i=0;i<4;++i,value>>=8) data[pos+i]=static_cast<std::uint8_t>(value);
    };
    if (n=="rhc_size") put(20,0xffffffff);
    else if (n=="rhc_short") put(20,12);
    else if (n=="rhc_loop") put(12,10);
    else if (n=="rhc_end") put(24,1);
    else if (n=="rhc_checks") put(28,999);
    else if (n=="rhc_credit") put(32,1);
    else if (n=="rhc_world") put(36,49);
    else if (n=="rhc_clock") put(40,Competition::interval);
    else if (n=="rhc_limit") put(52,0);
    else if (n=="rhc_range") put(52,8);
    else if (n=="rhc_id") put(56,1);
    else if (n=="rhc_car") put(60,1);
    else if (n=="rhc_owner") put(64,2);
    else if (n=="rhc_absent") put(64,200);
    else if (n=="rhc_logo") put(68,1);
    else if (n=="rhc_zero") put(80,0);
    else if (n=="rhc_reserved") put(88,1);
    else if (n=="rhc_used") put(96,1);
    else if (n=="rhc_wins") put(100,0x80000000u);
    else if (n=="rhc_grants") put(104,4097);
    else if (n=="rhc_debt" || n=="rhc_expired" || n=="rhc_future") {
        CHECK(g.post(-capital-1) && g.wait(10,f));
        data=g.save({});
        if (n=="rhc_debt") put(24,1);
        else put(32,n=="rhc_expired" ? 9 : 971);
    } else if (n=="rhc_worker" || n=="rhc_prepaid") {
        auto other=Employment::start(f[0],capital).value();
        earn(other);
        CHECK(other.invite(2,{f[1],fee,0,0,true}) && other.hire(2)==HireStatus::hired);
        data=other.save({});
        if (n=="rhc_worker") put(36,1);
        else put(44,0xffffffff);
    } else if (n=="rhc_crc") put(48,15);
    else return false;
    if (n!="rhc_crc") put(static_cast<unsigned>(data.size()-4),detail::checksum({data.data(),data.size()-4}));
    CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({data.data(),data.size()},{},f,sites())));
    return true;
}

bool check(Name n) { return debt(n) || wages(n) || expense(n) || rivals(n) || session_cases(n) || snapshot(n); }

int survey(const char* root,const char* goods,const char* vehicles,const char* dest) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto product=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(product!=products.end());
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    const auto save=[&](const Employment& game,const char* file) {
        const auto data=game.save(inputs);
        auto loaded=std::get<Employment>(Employment::load({data.data(),data.size()},inputs,f));
        CHECK(loaded.save(inputs)==data);
        std::ofstream out(std::filesystem::u8path(dest)/file,std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
        out.close();
        CHECK(out);
        return loaded;
    };
    const auto pool=drivers(f);
    for (const auto& a:pool) {
        const auto factor=f.at(a.variant).ai_cost_factor;
        std::cout<<"c "<<a.id<<' '<<a.variant<<' '<<std::llround(factor*1e9)
                 <<' '<<*operating_cost(factor,10000,false)<<' '<<*operating_cost(factor,10000,true)<<'\n';
    }
    std::uint32_t id=0;
    double metres=0;
    while (std::cin>>id>>metres) {
        CHECK(id>=2 && id<=51);
        const auto factor=f.at(pool.at(id-2).variant).ai_cost_factor;
        std::cout<<"p "<<id<<' '<<*operating_cost(factor,metres,false)<<'\n';
    }
    CHECK(std::cin.eof());
    for (unsigned i=1;i<=128;++i) {
        auto ranks=Employment::start(f[64],capital)->table(f).value();
        Competition rivals;
        CHECK(rivals.open(f,first_period,i) && rivals.post_leg({18,first_period,100,1000*money,true,first_period+500},ranks));
        CHECK(rivals.advance(first_period+1,pool,ranks,0));
        const auto& leader=*rivals.firms.find(18);
        unsigned pick=0;
        for (const auto& a:rivals.firms.accounts()) if (a.second.employer) pick=a.first;
        std::cout<<"h "<<i<<' '<<pick<<' '<<leader.cash<<' '<<leader.licences.count()<<' '<<leader.logo<<'\n';
    }
    auto g=Employment::start(f[64],capital).value();
    const auto& zil=c.vehicles.at(f[64].slot);
    const auto& kamaz=c.vehicles.at(f[72].slot);
    CHECK(g.open_competition(f,2) && g.wait(48*Competition::interval,f));
    const auto first=g.now();
    std::vector<Entrant> grid{{kamaz,1,Location{147,0,0},{},72,18}};
    auto road=job(zil,owner(g).cash,0,*product,&grid);
    finish(road);
    const auto& car=road.race()->drivers().at(0);
    CHECK(road.place()==2 && car.finish && car.finish<road.state().tick && g.receive(road,&f));
    const auto& leader=*g.competition()->firms.find(18);
    std::cout<<"r "<<first<<' '<<g.now()<<' '<<car.finish<<' '<<std::llround(car.career_metres*1e9)
             <<' '<<car.transaction_micro<<' '<<leader.cash<<' '<<leader.licences.count()<<' '
             <<g.competition()->next<<' '<<owner(g).cash<<'\n';
    CHECK(leader.licences.count()==1 && g.competition()->wins.at(18)==1);
    auto next=save(g,"race.rhtc");
    CHECK(next.wait(next.competition()->next-next.now(),f) && !next.competition()->logos());
    CHECK(next.wait(1,f) && next.competition()->firms.find(6)->employer==18);
    save(next,"group.rhtc");
    auto worker=Employment::start(f[64],capital).value();
    earn(worker,zil,*product);
    const auto rate=worker.table(f)->advance(f[72]).value();
    CHECK(worker.invite(2,{f[72],rate,0,0,true}) && worker.hire(2)==HireStatus::hired);
    auto paid=save(worker,"paid.rhtc");
    const auto quote=paid.table(f)->advance(f[72]).value();
    const auto begin=owner(paid).cash;
    auto task=job(kamaz,0,0,*product);
    auto route=std::get<Delivery>(Delivery::create(task.order(),task.route(),kamaz));
    CHECK(route.enable_race({},{}));
    const auto work=paid.work(2,route,nullptr,&f);
    CHECK(work && work->delivered && work->expenses);
    std::cout<<"w "<<begin<<' '<<rate<<' '<<quote<<' '<<work->distance_mm<<' '<<work->expenses
             <<' '<<work->transaction<<' '<<owner(paid).cash<<' '<<paid.roster().find(2)->credit<<'\n';
    save(paid,"worked.rhtc");
    CHECK(paid.post(-owner(paid).cash-32000*money));
    save(paid,"debt.rhtc");
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==6 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5]);
    return atomic_main(argc,argv,check);
}
