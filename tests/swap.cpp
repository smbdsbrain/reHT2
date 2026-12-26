#include "firm_stand.hpp"

#include <reht2/sim/steering.hpp>
#include <reht2/session/detail/haulage_save.hpp>

namespace {
using namespace firm_stand;

constexpr DriverId worker=77,actor=3;
constexpr CabInput gas{{Selector::drive,1000,0}},left{{Selector::drive,1000,0},Turn::left},
    right{{Selector::drive,1000,0},Turn::right},stop{{Selector::drive,0,1000}},
    reverse{{Selector::reverse,1000,0}};
const std::vector<Product> goods{item};
const auto& pilot(const Employment& g) { return g.control()->order.value(); }
const auto& other(const Employment& g) { return g.haulers().at(actor).run.value(); }
const Account& hired(const Employment& g) { return *g.roster().find(worker); }

struct Lab {
    Fleet f=fleet(8);
    std::vector<VehicleSpec> specs{service_stand::truck(),service_stand::truck()};
    DepotMap map{};
    Supply stock{};
    Employment base;
    Lab():base(Employment::start(f[0],capital).value()) {
        f[2].price=220;
        f[2].slot=1;
        specs[1].slot=1;
        specs[1].mass_kg*=1.5f;
        f[2].capacity.kg=2000;
        for (auto& car:f) car.ai_cost_factor=3;
        for (auto& town:map.metres) for (auto& bay:town) bay.fill(1000.);
        for (auto& options:stock) options={0};
        base=Employment::start(f[0],capital).value();
        earn(base);
        CHECK(base.invite(worker,{f[2],fee,3*money,2*money,true}) &&
              base.hire(worker)==HireStatus::hired && base.open_competition(f,42));
    }
    FreightDesk desk(std::uint64_t profile=1357) const {
        return {DepotBoard::create(goods,stock,42,0,profile).value(),map,specs,
            [](unsigned code,unsigned target) {
                Itinerary r;
                r.from=depot_code(code); r.to=depot_code(target*100);
                const auto y=static_cast<double>(code/100)*5000;
                r.marks={{{0,y,0},0},{{200,y,0},200000}};
                r.receiver=ReceivingArea{{200,y,0},1,0,7.5,6,2,target*100};
                return r;
            }};
    }
    Employment start(unsigned ticks=241,bool both=true) const {
        auto g=base;
        auto d=desk();
        CHECK(g.send(worker,1,f,42) && g.wait(ticks,f,&d) && g.haulers().at(actor).run);
        if (both) CHECK(g.collect(301,d));
        return g;
    }
    Employment take(unsigned ticks=241,bool both=true) const {
        auto g=start(ticks,both);
        CHECK(g.exchange(worker,f));
        return g;
    }
    Employment copy(const Employment& g) const {
        const auto data=g.save({});
        CHECK(!data.empty() && valid_company_file({data.data(),data.size()}));
        auto game=std::get<Employment>(Employment::load({data.data(),data.size()},{},f));
        CHECK(game.save({})==data);
        return game;
    }
    bool push(Employment& g,CabInput input=gas,unsigned ticks=12) const {
        return g.drive(input,ticks,f,specs,goods);
    }
};
bool select(Name n,const Lab& s) {
    auto g=s.base;
    const auto now=g.now();
    const auto bytes=g.save({});
    const auto& f=s.f;
    auto d=s.desk();
    if (n=="pick_self") return !g.exchange(1,f) && g.save({})==bytes;
    if (n=="pick_zero") return !g.exchange(0,f) && g.save({})==bytes;
    if (n=="pick_world") return !g.exchange(actor,f) && g.save({})==bytes;
    if (n=="pick_guest") return g.invite(2,{f[4],fee}) && !g.exchange(2,f);
    if (n=="pick_unknown") return !g.exchange(99,f);
    if (n=="pick_stale") return g.dismiss(worker).status==ReleaseStatus::released && !g.exchange(worker,f);
    if (n=="pick_decline") return g.dismiss(worker,false).status==ReleaseStatus::declined && g.exchange(worker,f);
    if (n=="pick_closed") return !Employment::start(f[0],capital)->exchange(worker,f);
    if (n=="pick_failed") return g.post(-capital*2) && g.wait(Debt::delay+1,f) && g.debt().bankrupt && !g.exchange(worker,f);
    if (n=="pick_scarce") return g.post(-owner(g).cash) && g.exchange(worker,f) && owner(g).cash==0;
    if (n=="pick_foreign") return !g.send(actor,1,f,42) && g.save({})==bytes;
    if (n=="pick_town") return !g.send(worker,freight_towns,f,42);
    if (n=="pick_pool") return !g.dispatch(actor,1,f,42);
    if (n=="pick_empty") return !g.collect(399,d) && !g.control();
    if (n=="pick_none") return !s.push(g);
    if (n=="pick_unsupplied") { auto empty=s.desk(0); return !g.collect(301,empty); }
    if (n=="pick_road") { d.plan={}; return !g.collect(301,d) && g.save({})==bytes; }
    if (n=="pick_start") return g.send(worker,1,f,42) && g.haulers().at(actor).ready==now+1;
    if (n=="pick_once") return g.collect(301,d) && !g.collect(301,d);
    if (n=="pick_changed") { auto alt=s.desk(100); return g.wait(1,f,&d) && !g.collect(301,alt); }
    if (n=="pick_late") return g.wait(10,f,&d) && d.board.advance(g.now()+1) && !g.collect(301,d);
    if (n=="pick_idle") return g.exchange(worker,f) && !g.control()->order && !g.control()->human.parked &&
        s.copy(g).exchange(worker,f);
    if (n=="pick_parked") return g.exchange(worker,f) && g.send(worker,3,f,42) && g.wait(1,f,&d) &&
        other(g).code/100==3 && !g.send(worker,4,f,42);
    if (n=="pick_same") {
        auto a=Employment::start(f[2],capital).value();
        earn(a,s.specs[1]);
        CHECK(a.invite(worker,{f[2],fee}) && a.hire(worker)==HireStatus::hired && a.open_competition(f,42));
        return a.exchange(worker,f) && a.garage()->owned.id==2 && a.carriers(f).at(1).account==worker;
    }
    return false;
}

bool pair_case(Name n,const Lab& s) {
    const auto& f=s.f;
    auto g=s.start();
    const auto before=g;
    const auto& human=pilot(before);
    const auto& hired_run=other(before);
    const auto initial=before.markers(f);
    const auto* account=g.roster().find(worker);
    CHECK(g.exchange(worker,f));
    const auto& p=pilot(g);
    const auto& a=other(g);
    const auto markers=g.markers(f);
    if (n=="pair_player") return g.garage()->owned.id==2 && g.garage()->owned.slot==1;
    if (n=="pair_worker") return hired(g).terms.vehicle.id==0 && hired(g).terms.vehicle.slot==0;
    if (n=="pair_employee") return account==g.roster().find(worker) && account->employer==1;
    if (n=="pair_cash") return owner(g).cash==owner(before).cash && hired(g).cash==hired(before).cash;
    if (n=="pair_credit") return hired(g).credit==hired(before).credit && hired(g).used_mm==hired(before).used_mm;
    if (n=="pair_terms") return hired(g).terms.fee==fee && hired(g).terms.indexed;
    if (n=="pair_assets") return !hired(g).terms.equipment && !hired(g).terms.cargo &&
        g.control()->equipment==3*money && g.control()->cargo==2*money;
    if (n=="pair_licence") return owner(before).licences.count()==owner(g).licences.count();
    if (n=="pair_clock") return g.now()==before.now() && g.competition()->next==before.competition()->next;
    if (n=="pair_position") return p.cab.y==5000 && p.cab.x==hired_run.cab.x && a.cab.y==15000 && !a.cab.x;
    if (n=="pair_velocity") return p.speed==hired_run.speed && p.speed>0 && a.speed==0;
    if (n=="pair_route") return p.code==hired_run.code && a.code==301 && p.target==hired_run.target && a.target==human.target;
    if (n=="pair_ticket") return p.ticket==hired_run.ticket && a.ticket==human.ticket && a.ticket!=p.ticket;
    if (n=="pair_due") return p.due==hired_run.due && a.due==human.due && a.due!=p.due;
    if (n=="pair_quote") return p.rate==hired_run.rate && a.rate==human.rate && p.value==hired_run.value;
    if (n=="pair_load") return p.quantity==hired_run.quantity && a.quantity==human.quantity && p.integrity==hired_run.integrity;
    if (n=="pair_motion") return p.progress==hired_run.progress && p.travel==hired_run.travel && !a.travel;
    if (n=="pair_camera") return markers.front().controlled && !markers.back().controlled &&
        markers.front().pose->x==initial.back().pose->x && markers.front().pose->yaw==p.cab.yaw;
    if (n=="pair_logo") return markers.size()==2 && markers[0].logo && markers[0].logo==markers[1].logo;
    if (n=="pair_icon") return markers[1].driver==worker && markers[1].carrier==actor &&
        markers[1].cargo==a.cargo && markers[1].pose->y==a.cab.y && markers[1].due==a.due;
    if (n=="pair_world") return g.competition()->firms.find(actor)->terms.vehicle.id==0 && g.carriers(f)[1].variant==0;
    if (n=="pair_duplicate") return !g.carriers(f)[0].account && g.carriers(f)[1].account==worker;
    if (n=="pair_locked") return g.carriers(f)[1].occupied && !g.carriers(f)[0].occupied && !g.send(worker,2,f,1);
    if (n=="pair_dismiss") return g.dismiss(worker).status==ReleaseStatus::declined;
    if (n=="pair_busy") return !g.dispatch(actor,1,f,42) && !g.open_competition(f,1);
    if (n=="pair_rank") return g.table(f)->total==before.table(f)->total && g.table(f)->share(1)==before.table(f)->share(1);
    if (n=="pair_rate") return g.table(f)->advance(hired(g).terms.vehicle)!=before.table(f)->advance(hired(before).terms.vehicle);
    if (n=="pair_receipt") {
        auto d=job(s.specs[1],owner(g).cash,g.consecutive_wins(),item);
        d.step(DepotAction::load);
        while (!d.finished() && d.state().tick<14000) d.step();
        return d.success() && !g.receive(d,&f);
    }
    if (n=="pair_clear") {
        auto single=s.take(241,false);
        return single.control()->order && !single.haulers().at(actor).run && !single.markers(f).back().pose;
    }
    if (n=="pair_back") return g.exchange(worker,f) && pilot(g).cab.y==human.cab.y &&
        other(g).ticket==hired_run.ticket && hired(g).terms.cargo==2*money && hired(g).terms.equipment==3*money;
    if (n=="pair_cycle") {
        const auto data=g.save({});
        for (int i=0;i<20;++i) CHECK(g.exchange(worker,f));
        return data==g.save({});
    }
    if (n=="pair_three") {
        auto group=Employment::start(f[0],capital).value();
        earn(group); earn(group);
        CHECK(group.invite(worker,{f[2],fee}) && group.hire(worker)==HireStatus::hired);
        CHECK(group.invite(9,{f[4],fee}) && group.hire(9)==HireStatus::hired && group.open_competition(f,42));
        CHECK(group.exchange(worker,f) && group.exchange(9,f));
        auto loaded=s.copy(group);
        return loaded.garage()->owned.id==4 && hired(loaded).terms.vehicle.id==0 &&
               loaded.roster().find(9)->terms.vehicle.id==2 && loaded.markers(f).size()==3;
    }
    return false;
}

bool motion(Name n,const Lab& s) {
    auto g=s.take();
    const auto& f=s.f;
    const auto raw=g.save({});
    const auto old=g;
    if (n=="move_zero") return !s.push(g,gas,0) && raw==g.save({});
    if (n=="move_long") return !s.push(g,gas,100001) && raw==g.save({});
    if (n=="move_gas") return !s.push(g,{{Selector::drive,1001,0}}) && g.save({})==raw;
    if (n=="move_brake") return !s.push(g,{{Selector::drive,0,1001}}) && g.save({})==raw;
    if (n=="move_turn") return !s.push(g,{{},static_cast<Turn>(9)}) && g.save({})==raw;
    if (n=="move_vehicle") return !g.drive(gas,12,f,{s.specs[0]},goods) && g.save({})==raw;
    if (n=="move_cargo") return !g.drive(gas,12,f,s.specs,{}) && g.save({})==raw;
    if (n=="move_nan") { auto bad=goods; bad[0].unit_kg=NAN; return !g.drive(gas,12,f,s.specs,bad) && g.save({})==raw; }
    if (n=="move_wait") return g.wait(30,f) && pilot(g).travel==pilot(old).travel && other(g).travel>0;
    if (n=="move_reverse") {
        auto a=s.take(1);
        CHECK(s.push(a,reverse,120));
        return pilot(a).cab.x<0 && pilot(a).speed<0 && s.copy(a).exchange(worker,f);
    }
    if (n=="move_stop") return s.push(g,stop,120) && pilot(g).speed<pilot(old).speed;
    if (n=="move_pause") return s.push(g,{},1) && g.control()->human.gear==1;
    if (n=="move_right") return s.push(g,right) && pilot(g).cab.y<5000 && pilot(g).cab.wheel<0;
    if (n=="move_near") {
        auto a=s.base;
        auto d=s.desk();
        return a.send(worker,1,f,42) && a.wait(10,f,&d) && a.collect(101,d) &&
            s.push(a,gas,5) && other(a).motion.local() && other(a).motion.ticks==5;
    }
    CHECK(s.push(g,left,24));
    if (n=="move_left") return pilot(g).cab.y>5000 && pilot(g).cab.wheel>0 && pilot(g).cab.yaw>0;
    if (n=="move_drive") return g.control()->human.gear>=2 && pilot(g).speed>pilot(old).speed;
    if (n=="move_local") return pilot(g).motion.local() && pilot(g).motion.ticks==24;
    if (n=="move_travel") return pilot(g).travel>pilot(old).travel && pilot(g).progress>pilot(old).progress;
    if (n=="move_clock") return g.now()==old.now()+24 && pilot(g).due==pilot(old).due;
    if (n=="move_auto") return other(g).travel==24*Haul::step_units && !other(g).motion.local();
    if (n=="move_wages") return hired(g).credit<hired(old).credit && owner(g).cash<owner(old).cash;
    if (n=="move_both") return pilot(g).cab.x>pilot(old).cab.x && other(g).cab.x>0;
    if (n=="move_fuel") return g.condition() && g.condition()->slot==1 && g.condition()->fuel_ppb<Condition::full;
    if (n=="move_odo") return g.condition()->odometer_mm>0 && g.condition()->tyres_ppb<Condition::full;
    if (n=="move_reset") {
        const auto angle=pilot(g).cab.wheel;
        return s.push(g,{},1) && pilot(g).cab.wheel<angle;
    }
    if (n=="move_split") {
        auto split=old;
        for (unsigned i=0;i<24;++i) CHECK(s.push(split,left,1));
        return split.save({})==g.save({});
    }
    const auto used=g.condition();
    const auto travelled=pilot(g).travel;
    const auto before=std::llround(pilot(g).metres()*1000);
    CHECK(g.exchange(worker,f));
    if (n=="move_hand") return g.condition() && !g.condition()->slot &&
        g.condition()->odometer_mm==static_cast<std::uint64_t>(std::llround(pilot(g).metres()*1000)) &&
        g.control()->crew.at(actor).condition==used;
    if (n=="move_keys") return pilot(g).cab.wheel==0 && other(g).cab.wheel>0 && g.control()->human.gear==1;
    if (n=="move_stay") return pilot(g).cab.y==15000 && other(g).cab.y>5000 && other(g).travel==travelled;
    if (n=="move_second") return s.push(g,gas,80) && other(g).travel>travelled && g.condition()->slot==0;
    if (n=="move_resume") {
        CHECK(used && s.push(g,gas,12) && g.exchange(worker,f));
        auto expected=*used;
        const auto wear=[](std::uint64_t mm) { return std::llround(double(mm)*100./3); };
        const auto prior=wear(expected.odometer_mm);
        expected.odometer_mm+=static_cast<std::uint64_t>(std::llround(pilot(g).metres()*1000)-before);
        expected.tyres_ppb-=static_cast<unsigned>(wear(expected.odometer_mm)-prior);
        return g.condition()==expected && pilot(g).travel>travelled;
    }
    return false;
}

bool settle(Name n,const Lab& s) {
    const auto& f=s.f;
    auto g=s.take(1664,false);
    const auto before=owner(g).cash;
    const auto credit=hired(g).credit;
    const auto rate=static_cast<Money>(std::llround(pilot(g).rate*1.e6));
    if (n=="end_deadline" || n=="end_expire") {
        const auto due=pilot(g).due;
        CHECK(g.wait(due-1-g.now(),f) && g.control()->order);
        if (n=="end_deadline") return s.push(g,gas,1) && !g.control()->order && owner(g).cash==before+rate;
        return g.wait(1,f) && !g.control()->order && owner(g).cash==before && g.control()->human.parked;
    }
    if (n=="end_staff") return g.exchange(worker,f) && g.wait(1,f) &&
        g.haulers().at(actor).delivered==1 && owner(g).cash>before && hired(g).credit<credit;
    if (n=="end_both") {
        auto a=s.take(1664,true);
        const auto ticket=other(a).ticket;
        return s.push(a,gas,1) && !a.control()->order && other(a).ticket==ticket && other(a).travel>0;
    }
    if (n=="end_double") {
        auto a=s.start(1664);
        CHECK(a.exchange(worker,f) && s.push(a,gas,1) && !a.control()->order);
        const auto paid=owner(a).cash;
        return a.wait(3000,f) && a.haulers().at(actor).delivered==1 && owner(a).cash>paid;
    }
    CHECK(s.push(g,gas,8) && !g.control()->order);
    if (n=="end_tick") return g.now()==s.base.now()+1665;
    if (n=="end_pay") return owner(g).cash==before+rate;
    if (n=="end_credit") return hired(g).credit==credit;
    if (n=="end_stop") return !s.push(g,gas,1) && owner(g).cash==before+rate;
    if (n=="end_marker") return g.markers(f)[0].pose->x>=192.5 && !g.markers(f)[0].cargo;
    if (n=="end_park") return g.exchange(worker,f) && g.markers(f)[1].pose->x>=192.5;
    if (n=="end_repeat") return s.copy(g).wait(100,f) && g.wait(100,f) && owner(g).cash==before+rate;
    if (n=="end_dismiss") return g.dismiss(worker).status==ReleaseStatus::released && g.markers(f).size()==1 &&
        !g.exchange(worker,f) && s.copy(g).carriers(f)[1].variant==0;
    if (n=="end_new") { auto d=s.desk(); return g.collect(301,d) && !pilot(g).progress && !g.control()->human.parked; }
    if (n=="end_worker_again") { auto d=s.desk(); return g.send(worker,2,f,5) && g.wait(1,f,&d) && other(g).code/100==2; }
    return false;
}

bool file(Name n,const Lab& s) {
    auto g=s.take();
    CHECK(s.push(g,left) && g.exchange(worker,s.f));
    auto data=g.save({});
    const auto bytes=[&]{return base::ByteView{data.data(),data.size()};};
    if (n=="save_version") return data[4]==12 && valid_company_file(bytes());
    if (n=="save_prior") {
        auto old=s.base;
        return s.base.save({})[4]==10 && old.dispatch(2,1,s.f,42) && s.copy(old).save({})[4]==11;
    }
    if (n=="save_read") return s.copy(g).control()->crew.at(actor).condition->slot==1;
    if (n=="save_repeat") return s.copy(g).save({})==data;
    if (n=="save_control") {
        auto restored=s.copy(g);
        return s.push(g,right,37) && s.push(restored,right,37) && g.save({})==restored.save({});
    }
    if (n=="save_exchange") {
        auto restored=s.copy(g);
        return restored.exchange(worker,s.f) && g.exchange(worker,s.f) && g.save({})==restored.save({});
    }
    if (n=="save_motion") {
        auto restored=s.copy(g);
        return restored.wait(13,s.f) && g.wait(13,s.f) && g.save({})==restored.save({});
    }
    if (n=="save_identity") return std::holds_alternative<base::Diagnostic>(Employment::load(bytes(),{0,2},s.f));
    const auto get=[&](unsigned at){return *base::Reader({data.data()+at,4}).u32_le();};
    const auto put=[&](unsigned at,unsigned value){
        for (unsigned i=0;i<4;++i,value>>=8) data.at(at+i)=static_cast<std::uint8_t>(value);
    };
    const auto jobs=24+get(20),size=jobs+4+get(jobs),at=size+4,run=at+36;
    const auto count=run+236+12*get(run+12),row=count+4,state=row+32;
    CHECK(get(count)==1 && get(row)==actor && get(row+4)==worker && get(state)==1);
    if (n=="save_small") put(size,39);
    else if (n=="save_huge") put(size,0xffffffff);
    else if (n=="save_tools") put(at+4,0xffffffff);
    else if (n=="save_cargo") put(at+12,0xffffffff);
    else if (n=="save_gear") put(at+16,15);
    else if (n=="save_speed") put(at+24,0x7ff00000);
    else if (n=="save_park") put(at+28,2);
    else if (n=="save_active") put(at+32,2);
    else if (n=="save_ticket") put(run+24,0);
    else if (n=="save_width") put(run+12,999999);
    else if (n=="save_infinite") put(run+92,0x7ff00000);
    else if (n=="save_pose") put(run+92,0x40f00000);
    else if (n=="save_count") put(count,51);
    else if (n=="save_tail") put(count,0);
    else if (n=="save_world") put(row,1);
    else if (n=="save_missing") put(row,44);
    else if (n=="save_account") put(row+4,2);
    else if (n=="save_self") put(row+4,1);
    else if (n=="save_variant") put(row+8,4);
    else if (n=="save_type") put(row+8,9999);
    else if (n=="save_slot") put(state,0);
    else if (n=="save_equip") put(state+4,255);
    else if (n=="save_fuel") put(state+12,Condition::full+1);
    else if (n=="save_damage") put(state+36,Condition::full+1);
    else if (n=="save_engine") put(state+56,Condition::full+1);
    else if (n=="save_fire") put(state+64,10);
    else if (n=="save_checksum") put(at+16,2);
    else return false;
    if (n!="save_checksum") put(static_cast<unsigned>(data.size()-4),detail::checksum({data.data(),data.size()-4}));
    return std::holds_alternative<base::Diagnostic>(Employment::load(bytes(),{},s.f));
}

bool check(Name n) {
    static const Lab lab;
    if (n.substr(0,5)=="pick_") return select(n,lab);
    if (n.substr(0,5)=="pair_") return pair_case(n,lab);
    if (n.substr(0,5)=="move_") return motion(n,lab);
    if (n.substr(0,4)=="end_") return settle(n,lab);
    if (n.substr(0,5)=="save_") return file(n,lab);
    return false;
}

int survey(const char* root,const char* goods_file,const char* vehicles,const char* dest) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods_file),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods_file,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto product=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(product!=products.end());
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    auto base=Employment::start(f.at(64),capital).value();
    earn(base,c.vehicles.at(f[64].slot),*product);
    CHECK(base.open_competition(f,42));
    for (const auto& row:drivers(f)) {
        auto game=base;
        const auto id=1000+row.id;
        const auto& vehicle=f.at(row.variant);
        const auto rate=game.table(f)->advance(vehicle).value();
        CHECK(game.invite(id,{vehicle,rate,0,0,true}) && game.hire(id)==HireStatus::hired);
        const auto cash=owner(game).cash;
        const auto total=game.table(f)->total;
        const auto credit=game.roster().find(id)->credit;
        CHECK(game.exchange(id,f) && game.garage()->owned.id==row.variant && game.table(f)->total==total);
        auto bytes=game.save(inputs);
        auto restored=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},inputs,f));
        CHECK(restored.save(inputs)==bytes && restored.carriers(f).at(row.id-2).account==id &&
              restored.exchange(id,f) && restored.garage()->owned.id==64 && restored.table(f)->total==total &&
              restored.roster().find(id)->terms.vehicle.id==row.variant && restored.roster().find(id)->credit==credit &&
              owner(restored).cash==cash);
        std::cout << row.id << ' ' << row.variant << ' ' << vehicle.slot << ' ' << total << ' ' << rate << '\n';
    }
    const auto price=base.table(f)->advance(f[72]).value();
    CHECK(base.invite(2,{f[72],price,0,0,true}) && base.hire(2)==HireStatus::hired);
    const auto data=base.save(inputs);
    std::ofstream out(std::filesystem::u8path(dest),std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
    out.close();
    CHECK(out && !data.empty());
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==6 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5]);
    return atomic_main(argc,argv,check);
}
