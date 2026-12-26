#include "encounter_stand.hpp"

#include <reht2/session/detail/haulage_save.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/session/profile_book.hpp>
#include <cstring>

bool profile_case(firm_stand::Name,const reht2::session::Employment&);

namespace {
using namespace encounter_stand;

bool physics(Name n) {
    std::vector<MovingTruck> pair{body(1,0,12),body(3,2.56,12,pi,10000)};
    Contacts c;
    const auto step=[&]{return resolve_fleet(pair,c,9);};
    if (n=="pair_zero") return !resolve_fleet(pair,c,0);
    if (n=="pair_order") { std::reverse(pair.begin(),pair.end()); return !step(); }
    if (n=="pair_duplicate") { pair[1].id=1; return !step(); }
    if (n=="pair_owner") { pair[0].id=0; return !step(); }
    if (n=="pair_index") { pair[1].id=52; return !step(); }
    if (n=="pair_mass") { pair[1].motion.mass=0; return !step(); }
    if (n=="pair_invalid") { pair[0].motion.to.x=NAN; return !step(); }
    if (n=="pair_speed") { pair[1].motion.speed=INFINITY; return !step(); }
    if (n=="pair_many") { pair.resize(52); return !step(); }
    if (n=="pair_empty") { pair.clear(); return step() && !c.count; }
    if (n=="pair_one") { pair.pop_back(); return step() && !c.count; }
    if (n=="pair_open") { pair[1]=body(3,2.46,-30,pi); return step() && !c.count; }
    if (n=="pair_stop") { pair[0]=body(1,0,0); pair[1]=body(3,2.46,0,pi); return step() && !c.count; }
    if (n=="pair_sedan") { pair[0].motion.body=Body::car; return step() && !c.count; }
    if (n=="pair_sweep") { pair[0].motion.to.x=101.; return !step(); }
    if (n=="pair_follow") { pair[1]=body(3,8.9,1); return step() && c.count==1 && c.last.hit.nx<0; }
    if (n=="pair_bridge") { pair[1].motion.from.z=pair[1].motion.to.z=2.501; return step() && !c.count; }
    if (n=="pair_under") { pair[1].motion.from.z=pair[1].motion.to.z=-2.499; return step() && c.count==1; }
    if (n=="pair_all") {
        for (unsigned id=2;id<=51;++id) if (id!=3) pair.push_back(body(id,25.*id,10));
        std::swap(pair[1],pair[2]);
        return step() && c.count==1 && c.last.b==3;
    }
    if (n=="pair_time" || n=="pair_tie" || n=="pair_peak" || n=="pair_remove") {
        pair.push_back(body(4,0,n=="pair_tie" ? 12 : 24));
        pair.push_back(body(5,2.56,n=="pair_tie" ? 12 : 24,pi));
        for (unsigned i:{2u,3u}) pair[i].motion.from.y=pair[i].motion.to.y=50;
        CHECK(step() && c.count==2);
        if (n=="pair_time") return c.last.a==1 && close(c.last.hit.time,.5);
        if (n=="pair_tie") return c.last.b==5;
        if (n=="pair_peak") return pair[2].strength()>pair[0].strength() && pair[1].strength()>0;
        c.remove(1);
        return c.touching.size()==1 && c.touching[0].a==4;
    }
    const auto initial=pair;
    CHECK(step() && c.count==1 && c.touching.size()==1);
    const auto& a=pair[0].motion;
    const auto& b=pair[1].motion;
    const auto& e=c.last;
    if (n=="pair_tick") return e.tick==9 && e.a==1 && e.b==3 && close(e.hit.time,.5);
    if (n=="pair_impulse") return close(e.hit.impulse,80000.) && close(e.first,16.) && close(e.second,8.);
    if (n=="pair_position") return close(e.hit.x,1.28) && close(e.hit.y,0) && close(e.hit.nx,-1.);
    if (n=="pair_contact") return close(b.to.x-a.to.x,2.46);
    if (n=="pair_energy") return a.mass*a.speed*a.speed+b.mass*b.speed*b.speed<(a.mass+b.mass)*144;
    if (n=="pair_momentum") return close(a.mass*a.speed-b.mass*b.speed,-60000.);
    if (n=="pair_stick") return close(a.speed,-4.) && close(b.speed,4.);
    if (n=="pair_exchange") { c.exchange(1,3); return c.touching.front().nx>0 && e.hit.nx<0; }
    if (n=="pair_third") { c.exchange(1,5); return c.touching[0].a==3 && c.touching[0].b==5 && c.touching[0].nx>0; }
    if (n=="pair_release") { pair.clear(); return step() && c.touching.empty() && c.count==1; }
    if (n=="pair_again") { c.remove(3); pair=initial; return step() && c.count==2; }
    if (n=="pair_turn") { c.touching[0].nx=1.; pair=initial; return step() && c.count==2; }
    pair=initial;
    CHECK(step() && c.count==1);
    if (n=="pair_rest") return !pair[0].peak && !pair[1].peak;
    if (n=="pair_push") return close(a.speed,-4.) && close(b.speed,4.);
    return false;
}

bool contact(Name n,const Lab& s) {
    if (n=="cab_gate" || n=="cab_cut" || n=="cab_after" || n=="cab_gate_save") {
        // The free sweep reaches the receiver at 684 mm. An opposing
        // contact at 656 mm leaves the truck outside for one more tick.
        auto g=s.start({n=="cab_gate" ? 5. : 0.,0,3.116,8.184});
        CHECK(s.push(g));
        if (n=="cab_gate") return !g.contacts().count && g.haulers().at(actor).delivered==1;
        CHECK(g.contacts().count==1 && g.haulers().at(actor).run);
        if (n=="cab_cut") return !other(g).arrived && !g.haulers().at(actor).delivered &&
            !inside(*other(g).road.receiver,other(g).cab);
        if (n=="cab_gate_save") return s.read(g.save({})).contacts().touching.size()==1;
        const auto open=owner(g).cash;
        return s.push(g,1) && g.haulers().at(actor).delivered==1 && owner(g).cash>open &&
            g.contacts().count==1 && g.contacts().touching.empty();
    }
    if (n=="cab_rival" || n=="cab_foreign" || n=="cab_bill") {
        auto g=s.base;
        auto desk=s.desk();
        CHECK(g.dispatch(4,1,s.f,42) && g.wait(2,s.f,&desk) && g.collect(301,desk));
        const auto open=owner(g).cash;
        CHECK(s.push(g));
        if (n=="cab_rival") return g.contacts().last.b==4 && !g.control()->crew.count(4) &&
            g.haulers().at(4).run->integrity<1 && pilot(g).integrity<1;
        if (n=="cab_foreign") return s.read(g.save({})).contacts().touching.at(0).b==4;
        return g.wait(3000,s.f) && g.haulers().at(4).delivered==1 && owner(g).cash==open;
    }
    if (n=="cab_pass") { auto g=s.start({2.461}); return s.push(g,50) && !g.contacts().count; }
    if (n=="cab_over") { auto g=s.start({0,2.501}); return s.push(g,50) && !g.contacts().count; }
    if (n=="cab_glance") { auto g=s.start({1.}); return s.push(g,8) && g.contacts().last.hit.ny<-.3; }
    auto g=s.start();
    if (n=="cab_pre") return s.push(g,4) && !g.contacts().count && other(g).motion.local() && pilot(g).integrity==1;
    const auto data=g.save({});
    if (n=="cab_specs") return !g.drive({},5,s.f,{s.specs[0]},goods) && g.save({})==data;
    if (n=="cab_slot") { auto v=s.specs; v[1].slot=2; return !g.drive({},5,s.f,v,goods) && g.save({})==data; }
    if (n=="cab_resist") { auto p=goods; p[0].resistance=1; return g.drive({},5,s.f,s.specs,p) &&
        g.contacts().count==1 && other(g).integrity==1 && pilot(g).integrity==1; }
    const auto start=g.now();
    const auto original=other(g);
    const auto credit=hired(g).credit;
    CHECK(s.push(g) && g.contacts().count==1);
    const auto& a=pilot(g);
    const auto& b=other(g);
    const auto& c=g.contacts();
    const auto& e=c.last;
    if (n=="cab_pair") return e.a==1 && e.b==actor && e.tick==start+5 && e.tick==g.now();
    if (n=="cab_fraction") return e.hit.time>0 && e.hit.time<1 && e.hit.x>1.22 && e.hit.x<1.24;
    if (n=="cab_two") return a.integrity<b.integrity && b.integrity<1.;
    if (n=="cab_delta") return close(a.integrity,1.-.005*e.first) && close(b.integrity,1.-.005*e.second);
    if (n=="cab_weight") return close(e.first*(s.specs[0].mass_kg+item.unit_kg*a.quantity),e.hit.impulse) &&
        close(e.second*(s.specs[1].mass_kg+item.unit_kg*b.quantity),e.hit.impulse);
    if (n=="cab_stop") return a.speed<0 && b.speed>0 && close(a.speed,-b.speed);
    if (n=="cab_length") return b.travel-original.travel<5*Haul::step_units && a.travel>0;
    if (n=="cab_gap") return close(b.cab.x-a.cab.x,2.46);
    if (n=="cab_odometer") return b.motion.local_um>0 && std::abs(static_cast<double>(b.motion.local_um)*1.e-6-(original.cab.x-b.cab.x))<.000005;
    if (n=="cab_wages") return hired(g).credit<credit;
    if (n=="cab_human") return g.condition() && g.condition()->extended();
    if (n=="cab_staff") return seat(g).condition && seat(g).condition->extended();
    if (n=="cab_price") { auto paid=b; paid.arrived=true; return paid.payment()>0 && paid.payment()<std::llround(b.rate*1.e6); }
    if (n=="cab_segment") { auto t=s.read(data); return s.push(t,4) && s.push(t,1) && t.save({})==g.save({}); }
    const auto before=g;
    if (n=="cab_later" || n=="cab_once") {
        CHECK(g.wait(3000,s.f) && g.haulers().at(actor).delivered==1 && g.contacts().touching.empty());
        const auto paid=owner(g).cash;
        if (n=="cab_later") return paid>owner(before).cash && !g.haulers().at(actor).run;
        return g.wait(3000,s.f) && owner(g).cash==paid && g.contacts().count==1;
    }
    CHECK(g.exchange(worker,s.f));
    if (n=="cab_swap") return pilot(g).integrity==other(before).integrity && other(g).integrity==pilot(before).integrity;
    if (n=="cab_history") return g.contacts().last.hit.nx==before.contacts().last.hit.nx && g.contacts().touching[0].nx>0;
    if (n=="cab_tools") return g.condition()==seat(before).condition && seat(g).condition==before.condition();
    if (n=="cab_return") return g.exchange(worker,s.f) && g.save({})==before.save({});
    if (n=="cab_resume") return s.push(g,1) && g.contacts().count==1 &&
        pilot(g).integrity==other(before).integrity && other(g).integrity==pilot(before).integrity;
    return false;
}

struct Image {
    Bytes data;
    unsigned get(unsigned i) const { return *base::Reader({data.data()+i,4}).u32_le(); }
    void put(unsigned i,unsigned v) {
        for (unsigned j=0;j<4;++j,v>>=8) data.at(i+j)=static_cast<std::uint8_t>(v);
    }
    void real(unsigned i,double v) {
        std::uint64_t raw;
        std::memcpy(&raw,&v,8);
        put(i,static_cast<unsigned>(raw)); put(i+4,static_cast<unsigned>(raw>>32));
    }
    unsigned jobs() const { return 24+get(20); }
    unsigned size() const { return jobs()+4+get(jobs()); }
    void checksum() { put(static_cast<unsigned>(data.size()-4),detail::checksum({data.data(),data.size()-4})); }
};
bool loss(Name n,const Lab& s) {
    auto g=s.start();
    Image snap{g.save({})};
    const auto ai=snap.jobs()+4+12+32,driver=snap.size()+4+36;
    CHECK(snap.get(ai)==other(g).code && snap.get(driver)==pilot(g).code);
    const auto both=n=="loss_two" || n=="loss_save" || n=="loss_again";
    const auto player=both || n=="loss_player" || n=="loss_amount";
    if (player) snap.real(driver+64,.0101);
    if (!player || both) snap.real(ai+64,.0101);
    snap.checksum();
    g=s.read(snap.data);
    const auto value=pilot(g).value;
    const auto staff=other(g).value;
    const auto start=owner(g).cash;
    const auto prior=other(g).metres();
    CHECK(s.push(g) && g.contacts().count==1 && g.contacts().touching.empty());
    const auto& hit=g.contacts().last;
    const auto charge=[](double cost,double dv){ return std::llround(cost*(1.-.0101*(1.-.005*dv))*1.e6); };
    const auto& h=g.haulers().at(actor);
    if (n=="loss_staff") return g.control()->order && !h.run && g.contacts().lost==1;
    if (n=="loss_time") return !h.delivered && !h.expired && h.ready==g.now()+1;
    if (n=="loss_charge") return std::abs((start-owner(g).cash)-charge(staff,hit.second))<10000;
    if (n=="loss_player") return !g.control()->order && g.control()->human.parked && h.run && g.contacts().lost==1;
    if (n=="loss_amount") return start-owner(g).cash==charge(value,hit.first)+
        *operating_cost(3,h.run->metres(),true)-*operating_cost(3,prior,true);
    if (n=="loss_two") return !g.control()->order && !h.run && g.contacts().lost==2 && !h.delivered;
    if (n=="loss_save") return s.read(g.save({})).contacts().lost==2;
    if (n=="loss_again") { const auto cash=owner(g).cash; return g.wait(120,s.f) &&
        !s.push(g) && owner(g).cash==cash && g.contacts().lost==2; }
    return false;
}
bool file(Name n,const Lab& s) {
    auto g=s.start();
    if (n=="save_old") return Image{g.save({})}.get(4)==12 && !s.read(g.save({})).contacts().count;
    CHECK(s.push(g) && g.contacts().touching.size()==1);
    Image snap{g.save({})};
    auto& data=snap.data;
    CHECK(!data.empty() && snap.get(4)==13);
    const auto at=snap.size()+4+snap.get(snap.size())-124;
    CHECK(snap.get(at)==1 && snap.get(at+96)==1 && snap.get(at+104)==actor);
    if (n=="save_live") return s.read(data).contacts().last.tick==g.now();
    if (n=="save_again") { auto t=s.read(data); return s.push(g,2) && s.push(t,2) &&
        t.save({})==g.save({}) && t.contacts().count==1; }
    if (n=="save_swap") { auto t=s.read(data); return t.exchange(worker,s.f) && g.exchange(worker,s.f) &&
        s.read(t.save({})).save({})==g.save({}); }
    if (n=="save_out") return g.wait(3000,s.f) && s.read(g.save({})).contacts().touching.empty();
    if (n=="save_empty") snap.put(at,0);
    else if (n=="save_many") snap.put(at+4,0xffffffff);
    else if (n=="save_loss") snap.put(at+8,3);
    else if (n=="save_future") snap.put(at+16,static_cast<unsigned>(g.now()+1));
    else if (n=="save_zero") snap.put(at+16,0);
    else if (n=="save_owner") snap.put(at+24,actor);
    else if (n=="save_actor") snap.put(at+28,1000);
    else if (n=="save_time") snap.real(at+32,1.00001);
    else if (n=="save_normal") snap.real(at+40,0);
    else if (n=="save_inf") snap.real(at+48,INFINITY);
    else if (n=="save_impulse") snap.real(at+56,-1.);
    else if (n=="save_point") snap.real(at+64,NAN);
    else if (n=="save_force") snap.real(at+80,401);
    else if (n=="save_other") snap.real(at+88,0);
    else if (n=="save_size") snap.put(at+96,1276);
    else if (n=="save_missing") snap.put(at+96,0);
    else if (n=="save_order") snap.put(at+100,actor);
    else if (n=="save_foreign") snap.put(at+104,4);
    else if (n=="save_unit") snap.real(at+108,2.);
    else if (n=="save_version") snap.put(4,12);
    else return false;
    snap.checksum();
    return std::holds_alternative<base::Diagnostic>(Employment::load({data.data(),data.size()},{},s.f));
}

bool road(Name n,const Lab& s) {
    const auto head=n.substr(0,5)=="live_";
    const auto remote=n=="end_long" || n=="end_miles" || n=="end_restore";
    const auto grid=n=="end_carry" || n=="end_ready" || n=="end_grid";
    auto g=s.start(head ? Road{0,0,n=="live_first" ? 2.67 : 3.116} : Road{5000,0,3.116,remote ? 5000. : 200.},n=="bind_busy");
    const auto initial=g.save({});
    const auto origin=g.now();
    const auto cash=owner(g).cash;
    const auto& truck=s.specs.front();
    std::vector<Entrant> drivers;
    if (grid) {
        drivers.push_back({truck,10*hz,Location{10,0,0},{},0,2});
        drivers.push_back({truck,1,Location{147,0,0},{},4,4});
    }
    if (n=="bind_pair") drivers.push_back({truck,1,Location{10,0,0},{},6,7});
    if (n=="bind_same") drivers.push_back({s.specs[1],1,Location{10,0,0},{},2,actor});
    if (n=="bind_bad") drivers.push_back({truck,1,Location{10,0,0},{},4,2});
    if (n=="end_wins") drivers.push_back({truck,10*hz,Location{10,0,0},{},0,2});
    const auto wins=g.consecutive_wins();
    const auto credit=hired(g).credit;
    const auto old_mm=static_cast<std::uint64_t>(std::llround(other(g).metres()*1000));
    auto d=job(truck,cash+(n=="bind_cash"),wins+(n=="bind_wins"),item,&drivers);
    if (head) CHECK(d.enable_fuel());
    auto desk=s.desk({5000});
    if (n=="bind_past") d.step(DepotAction::load);
    if (n=="bind_specs") return !RoadFleet::begin(g,d,s.f,{truck},goods);
    if (n=="bind_goods") return !RoadFleet::begin(g,d,s.f,s.specs,{});
    if (n=="bind_future") return desk.board.advance(origin+1) && !RoadFleet::begin(g,d,s.f,s.specs,goods,&desk);
    auto road=RoadFleet::begin(g,d,s.f,s.specs,goods,n=="end_next" ? &desk : nullptr);
    if (n=="bind_pair" || n=="bind_same" || n=="bind_bad" || n=="bind_cash" || n=="bind_wins" || n=="bind_busy" || n=="bind_past")
        return !road && g.save({})==initial;
    CHECK(road);
    if (n=="bind_early") return !road->commit(g,d) && g.save({})==initial;
    if (n=="bind_idle") return road->step(d) && !d.state().tick && road->current().now()==origin;
    if (n=="bind_wrong") { auto other_run=d; return !road->step(other_run,DepotAction::load) && !d.state().tick; }
    CHECK(road->step(d,DepotAction::load));
    const auto& live=road->current();
    if (n=="live_first") return live.contacts().last.tick==origin+1 && d.integrity()<1 && other(live).integrity<1;
    if (n=="live_shared") { d.step(); return d.state().tick==1 && live.now()==origin+1; }
    if (n=="live_load") return other(live).travel>other(g).travel && live.now()==origin+1;
    if (n=="live_dual") return !RoadFleet::begin(g,d,s.f,s.specs,goods);
    if (head) {
        while (d.state().tick<5) CHECK(road->step(d,DepotAction::none,DriveKey::release));
        if (n=="live_pair") return live.contacts().last.tick==live.now() && live.contacts().count==1;
        if (n=="live_force") return d.state().drive.speed_m_s<0 && other(live).speed<50./3.6;
        if (n=="live_cargo") return d.integrity()<other(live).integrity && other(live).integrity<1.;
        if (n=="live_hud") return dashboard(d,&g).order->integrity==d.integrity() && d.integrity()<1.;
        if (n=="live_cash") return dashboard(d,&g).cash_micro==owner(live).cash && owner(live).cash<cash;
        if (n=="live_private") return !road->commit(g,d) && !g.receive(d,&s.f) && g.save({})==initial;
        if (n=="live_common") {
            auto t=s.start();
            return s.push(t) && close(pilot(t).integrity,d.integrity()) &&
                close(other(t).integrity,other(live).integrity) &&
                close(live.contacts().last.hit.impulse,t.contacts().last.hit.impulse);
        }
        return false;
    }
    while (!d.finished() && d.state().tick<14000) CHECK(road->step(d));
    CHECK(d.success() && live.now()==origin+d.state().tick);
    if (n=="end_wrong") { auto duplicate=d; return !road->commit(g,duplicate) && g.save({})==initial; }
    if (n=="end_classic") return !g.receive(d,&s.f) && g.save({})==initial;
    if (n=="end_stale") { CHECK(g.post(1)); return !road->commit(g,d) && owner(g).cash==cash+1; }
    if (n=="end_changed") return g.wait(1,s.f) && !road->commit(g,d) && g.now()==origin+1;
    if (n=="end_end") return !road->step(d) && g.save({})==initial;
    if (n=="end_pre") return owner(live).cash>cash && dashboard(d,&g).cash_micro==
        owner(live).cash+d.balance_micro()-cash && g.save({})==initial;
    const auto* account=&owner(g);
    CHECK(road->commit(g,d));
    if (n=="end_clock") return g.now()==origin+d.state().tick && !g.contacts().count;
    if (n=="end_once") return !road->commit(g,d) && !g.receive(d,&s.f) && g.now()==live.now();
    if (n=="end_cash") return owner(g).cash==dashboard(d,&g).cash_micro && owner(g).cash>d.balance_micro();
    if (n=="end_account") return account==&owner(g) && account->cash==d.company_balance();
    if (n=="end_earned") return g.haulers().at(actor).delivered==1 && !g.haulers().at(actor).run;
    if (n=="end_credit") return hired(g).credit==hired(live).credit && hired(g).used_mm==hired(live).used_mm;
    if (n=="end_wins") return g.consecutive_wins()==wins+1;
    if (n=="end_next") return g.haulers().at(actor).delivered>0 && other(g).ticket && other(g).travel>0;
    if (n=="end_long") return other(g).travel==(d.state().tick+1)*Haul::step_units && !other(g).motion.local();
    if (n=="end_miles") {
        const auto mm=static_cast<std::uint64_t>(std::llround(other(g).metres()*1000));
        return credit-hired(g).credit==(mm-old_mm)*static_cast<std::uint64_t>(*g.table(s.f)->advance(s.f[2]));
    }
    if (n=="end_restore") return s.read(g.save({})).wait(120,s.f);
    if (n=="end_carry") return g.haulers().at(2).run && !g.haulers().at(2).run->travel;
    if (n=="end_ready") return g.haulers().at(4).ready && !g.haulers().at(4).run;
    if (n=="end_grid") return d.place()==2 && g.consecutive_wins()==0 && g.haulers().at(actor).delivered==1;
    return false;
}
bool relay(const Lab& s) {
    // At the player's receipt one employee is still in the race and
    // the other has a separate load. Continue both from a named slot.
    auto g=Employment::start(s.f[0],capital).value();
    earn(g); earn(g);
    CHECK(g.invite(worker,{s.f[2],fee,0,0,true}) && g.hire(worker)==HireStatus::hired);
    CHECK(g.invite(2,{s.f[0],fee,0,0,true}) && g.hire(2)==HireStatus::hired && g.open_competition(s.f,42));
    auto desk=s.desk({5000,0,3.116,600});
    CHECK(g.send(worker,1,s.f,42) && g.wait(2,s.f,&desk));
    const auto& v=s.specs[0];
    const std::vector<Entrant> grid{{v,10*hz,Location{10,0,0},{},0,2}};
    auto d=job(v,owner(g).cash,g.consecutive_wins(),item,&grid);
    auto live=RoadFleet::begin(g,d,s.f,s.specs,goods);
    CHECK(live && live->step(d,DepotAction::load));
    while (!d.finished() && d.state().tick<14000) CHECK(live->step(d));
    CHECK(d.success() && live->commit(g,d));
    CHECK(g.haulers().at(2).run && !g.haulers().at(2).run->ticket && other(g).ticket);
    CHECK(hired(g).employer==1 && g.roster().find(2)->employer==1);
    ProfileBook book;
    CHECK(book.add("A") && book.save("relay",g)==StoreResult::saved);
    const auto restore=[&] {
        const auto bytes=book.encode();
        auto loaded=ProfileBook::decode({bytes.data(),bytes.size()});
        CHECK(loaded);
        return s.read(loaded->lookup("relay")->data);
    };
    auto t=restore();
    CHECK(t.wait(1800,s.f) && t.haulers().at(2).delivered==1 && other(t).travel>other(g).travel);
    CHECK(book.save("relay",t,true)==StoreResult::saved);
    auto u=restore();
    CHECK(u.wait(2200,s.f) && g.wait(4000,s.f));
    return u.haulers().at(2).delivered==1 && u.haulers().at(actor).delivered==1 &&
        u.save({})==g.save({}) && owner(u).cash>owner(t).cash;
}

bool check(Name n) {
    static const Lab lab;
    if (n=="end_relay") return relay(lab);
    if (n.substr(0,5)=="pair_") return physics(n);
    if (n.substr(0,4)=="cab_") return contact(n,lab);
    if (n.substr(0,5)=="loss_") return loss(n,lab);
    if (n.substr(0,5)=="save_") return file(n,lab);
    if (n.substr(0,5)=="book_" || n.substr(0,5)=="user_" || n.substr(0,5)=="slot_" || n.substr(0,5)=="exit_")
        return profile_case(n,lab.base);
    return road(n,lab);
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
    const auto price=base.table(f)->advance(f[72]).value();
    CHECK(base.invite(2,{f[72],price,0,0,true}) && base.hire(2)==HireStatus::hired);
    Supply stock{};
    for (auto& bay:stock) bay={product->id};
    DepotMap network{};
    for (auto& town:network.metres) for (auto& bay:town) bay.fill(1000.);
    FreightDesk desk{DepotBoard::create(products,stock,42,0,1357).value(),network,c.vehicles,Road{}};
    CHECK(base.send(2,1,f,42) && base.wait(2,f,&desk) && base.haulers().at(18).run);
    const auto save=[&](const char* name) {
        const auto data=base.save(inputs);
        std::ofstream out(std::filesystem::u8path(dest)/name,std::ios::binary);
        out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
        out.close();
        CHECK(out && !data.empty());
    };
    save("staff.rhtc");
    const std::vector<Entrant> empty;
    auto d=job(c.vehicles.at(f[64].slot),owner(base).cash,base.consecutive_wins(),*product,&empty);
    CHECK(d.enable_fuel());
    auto road=RoadFleet::begin(base,d,f,c.vehicles,products);
    CHECK(road && road->step(d,DepotAction::load));
    for (int i=0;i<4;++i) CHECK(road->step(d,DepotAction::none,DriveKey::release));
    const auto& live=road->current();
    CHECK(live.contacts().count==1 && base.collect(301,desk));
    const auto& a=pilot(base);
    const auto& b=*base.haulers().at(18).run;
    const auto& h=live.contacts().last;
    std::cout << base.now() << ' ' << live.now() << ' ' << std::llround(h.hit.impulse*1.e3)
              << ' ' << std::llround(1.e9*d.integrity()) << ' '
              << std::llround(1.e9*live.haulers().at(18).run->integrity) << ' '
              << std::llround(c.vehicles.at(f[64].slot).mass_kg+std::round(a.quantity*product->unit_kg)) << ' '
              << std::llround(c.vehicles.at(f[72].slot).mass_kg+std::round(b.quantity*product->unit_kg)) << ' '
              << std::llround(product->resistance*1.e9) << ' ' << product->id << '\n';
    save("pair.rhtc");
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==6 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5]);
    return atomic_main(argc,argv,check);
}
