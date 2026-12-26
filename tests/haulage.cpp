#include "firm_stand.hpp"

#include <reht2/assets/depot.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/session/detail/haulage_save.hpp>

namespace {
using namespace firm_stand;

constexpr auto last=std::numeric_limits<std::uint64_t>::max();
constexpr auto step=Haul::step_units;
constexpr unsigned run_length=200000;
constexpr auto finish_at=(192500*Haul::units+step-1)/step;
const Location origin{};

Fleet trucks() {
    auto f=fleet(8);
    for (auto& v:f) v.ai_cost_factor=2;
    return f;
}
Itinerary path(unsigned code=101,unsigned target=2) {
    Itinerary r;
    r.from=depot_code(code); r.to=depot_code(target*100);
    r.marks={{{0,0,0},0},{{200,0,0},run_length}};
    r.legs={{"haul",run_length,false}};
    r.receiver=ReceivingArea{{200,0,0},1,0,7.5,6,2,target*100};
    return r;
}
struct Stand {
    Fleet f=trucks();
    std::vector<VehicleSpec> specs{service_stand::truck()};
    DepotMap map{};
    Supply stock{};
    Stand() {
        for (auto& town:map.metres) for (auto& bay:town) bay.fill(1000.);
        for (auto& options:stock) options={0};
    }
    FreightDesk desk(unsigned seed=42,std::uint64_t profile=1357) const {
        return {DepotBoard::create({item},stock,seed,0,profile).value(),map,specs,
                [](unsigned c,unsigned t){return path(c,t);}};
    }
    Employment start(unsigned id=2) const {
        auto g=Employment::start(f[0],capital).value();
        CHECK(g.open_competition(f,42));
        if (id) CHECK(g.dispatch(id,1,f,42));
        return g;
    }
    Employment copy(const Employment& g) const {
        const auto data=g.save({});
        CHECK(!data.empty() && valid_company_file({data.data(),data.size()}));
        auto game=std::get<Employment>(Employment::load({data.data(),data.size()},{},f));
        CHECK(game.save({})==data);
        return game;
    }
    DepotCard invoice() const {
        auto card=desk().board.preview(map,specs.front(),101).value();
        card.post.target=2;
        return card;
    }
    Haul haul() const { return Haul::load(invoice(),path(),0).value(); }
};
const Account& driver(const Employment& g,unsigned id=2) { return *g.competition()->firms.find(id); }
const Hauler& courier(const Employment& g,unsigned id=2) { return g.haulers().at(id); }

bool road(Name n) {
    if (n.substr(0,5)!="road_") return false;
    Stand s;
    auto h=s.haul();
    auto r=path();
    CHECK(h.valid(0) && !h.arrived);
    if (n=="road_exact") CHECK(h.arrival_mm==192500 && h.road.length()==run_length);
    else if (n=="road_zero") CHECK(h.advance(0)==0 && !h.travel && !h.progress && !h.arrived);
    else if (n=="road_rate") CHECK(h.advance(1080)==1080 && h.progress==125000*Haul::units && h.cab.x==125.);
    else if (n=="road_under") CHECK(h.advance(finish_at-1)==finish_at-1 && !h.arrived && !h.payment());
    else if (n=="road_at") CHECK(h.advance(finish_at)==finish_at && h.arrived && inside(*h.road.receiver,h.cab));
    else if (n=="road_long") CHECK(h.advance(last)==finish_at && h.arrived && h.metres()==192.5);
    else if (n=="road_once") CHECK(h.advance(finish_at) && !h.advance(1));
    else if (n=="road_bill") CHECK(h.advance(finish_at) && h.payment()==std::llround(h.rate*1.e6));
    else if (n=="road_loss") {
        auto damaged=s.invoice(); damaged.integrity=.68;
        h=Haul::load(damaged,r,0).value();
        CHECK(h.advance(finish_at) && h.payment()==std::llround((h.rate-h.value*.32)*1.e6));
    } else if (n=="road_split") {
        auto a=h;
        for (unsigned i=0;i<1234;++i) CHECK(a.advance(1));
        CHECK(h.advance(1234) && a.travel==h.travel && a.cab.x==h.cab.x && a.motion.total_um==h.motion.total_um);
    } else if (n=="road_corner") {
        r.marks={{{0,0,0},0},{{0,100,0},100000},{{200,100,0},300000},{{200,0,0},400000}};
        h=Haul::load(s.invoice(),r,0).value();
        CHECK(h.arrival_mm==394000 && h.advance(1080) && h.cab.y==100. && h.cab.x==25.);
    } else if (n=="road_first") {
        r.marks.push_back({{300,0,0},300000});
        h=Haul::load(s.invoice(),r,0).value();
        CHECK(h.road.marks.size()==2 && h.arrival_mm==192500);
    } else if (n=="road_grade") {
        r.marks.back().xyz[2]=150; r.receiver->centre[2]=150; r.receiver->half_z=10;
        h=Haul::load(s.invoice(),r,0).value();
        CHECK(h.road.length()==250000 && h.advance(1080) && h.cab.z==75.);
    } else if (n=="road_deck") {
        r.receiver->centre[2]=12;
        CHECK(!Haul::load(s.invoice(),r,0));
    } else if (n=="road_compact") {
        r.marks.clear();
        for (unsigned i=0;i<=20000;++i) r.marks.push_back({{i*.01,0,0},10*i});
        h=Haul::load(s.invoice(),r,0).value();
        CHECK(h.arrival_mm==192500 && h.road.marks.size()<6400);
    } else if (n=="road_far") {
        Location distant{0,800,0};
        CHECK(h.advance(finish_at,&distant)==finish_at && !h.motion.entries);
    } else if (n=="road_enter") {
        Location observer{0,80,0};
        CHECK(h.advance(1,&observer) && h.motion.local() && h.motion.entries==1);
    } else if (n=="road_above") {
        Location observer{0,80.001,0};
        CHECK(h.advance(1,&observer) && !h.motion.entries);
    } else if (n=="road_leave") {
        Location away{0,250,0};
        CHECK(h.advance(60,&origin) && h.advance(1,&away) && !h.motion.local() && h.motion.exits==1);
    } else if (n=="road_band") {
        Location mid{0,170,0};
        CHECK(h.advance(1,&mid) && !h.motion.local() && h.advance(1,&origin) && h.advance(1,&mid) && h.motion.local());
    } else if (n=="road_wake") {
        Location other{180,0,0};
        CHECK(h.advance(1100,&other) && h.motion.local() && h.motion.ticks<300);
    } else if (n=="road_local") {
        CHECK(h.advance(14000,&origin)>finish_at && h.arrived && h.motion.local() && crosses(*h.road.receiver,h.cab,h.cab));
    } else if (n=="road_curve") {
        r.marks.insert(r.marks.begin()+1,{{30,4,0},30000});
        h=Haul::load(s.invoice(),r,0).value();
        CHECK(h.advance(260,&origin) && h.motion.local() && h.cab.y>0 && h.cab.yaw>0);
    } else if (n=="road_partial") {
        auto a=h;
        CHECK(h.advance(400,&origin) && a.advance(20,&origin) && a.advance(380,&origin));
        CHECK(a.cab.x==h.cab.x && a.motion.local_um==h.motion.local_um && a.progress==h.progress);
    } else if (n=="road_align") {
        CHECK(h.advance(90,&origin));
        auto a=h.cab;
        CHECK(h.advance(1) && std::abs(h.cab.x-a.x)<.2 && !h.motion.local());
    } else if (n=="road_invalid") {
        Location nan{0,std::numeric_limits<double>::quiet_NaN(),0};
        CHECK(!h.advance(10,&nan) && !h.travel);
    } else return false;
    return true;
}

bool choice(Name n) {
    if (n.substr(0,5)!="pick_") return false;
    Stand s;
    auto card=s.invoice();
    auto r=path();
    auto d=s.desk();
    auto v=s.f[0];
    unsigned seed=42;
    if (n=="pick_issued") card.post.issued=1;
    else if (n=="pick_dead") card.post.due=0;
    else if (n=="pick_noid") card.post.ticket=0;
    else if (n=="pick_badprice") card.terms.lot.rate=-1;
    else if (n=="pick_integrity") card.integrity=0;
    else if (n=="pick_same") { card.post.target=1; r.to="0100"; }
    else if (n=="pick_slot") card.post.code=103;
    else if (n=="pick_address") r.to="0300";
    else if (n=="pick_badclock") card.terms.seconds=std::numeric_limits<double>::infinity();
    else if (n=="pick_receiver") r.receiver.reset();
    else if (n=="pick_detached") r.marks.clear();
    else if (n=="pick_missing") r.marks.front().xyz[0]=1.e8;
    else if (n=="pick_space") r.marks.front().xyz[1]=std::numeric_limits<double>::quiet_NaN();
    else if (n=="pick_over") r.marks.front().xyz[1]=200000;
    else if (n=="pick_first") r.marks.front().xyz[0]=200;
    else {
        if (n=="pick_none") d.plan={};
        else if (n=="pick_car") s.specs[0].body=Body::car;
        else if (n=="pick_wrong") v.slot=2;
        else if (n=="pick_gone") v.trucker=false;
        else if (n=="pick_stale") CHECK(d.board.advance(1));
        else if (n=="pick_invalid") d.plan=[](unsigned,unsigned){return std::optional<Itinerary>{};};
        else if (n=="pick_other") d.plan=[](unsigned c,unsigned t){return path(c+100,t);};
        else if (n=="pick_city") return !d.choose(v,11,0,seed);
        else if (n=="pick_time") return !d.choose(v,1,last,seed);
        else if (n=="pick_retry") {
            unsigned calls=0;
            d.plan=[&](unsigned c,unsigned t)->std::optional<Itinerary>{
                if (!calls++) return {};
                return path(c,t);
            };
            CHECK(d.choose(v,1,0,seed) && calls==2);
            return true;
        } else if (n=="pick_replay" || n=="pick_quote" || n=="pick_open" || n=="pick_hours") {
            auto a=d.choose(v,1,0,seed).value();
            if (n=="pick_replay") {
                unsigned other=42;
                auto b=d.choose(v,1,0,other).value();
                CHECK(a.ticket==b.ticket && other==seed);
            } else if (n=="pick_quote") CHECK(a.quantity==card.terms.lot.quantity && a.rate==card.terms.lot.rate);
            else if (n=="pick_open") CHECK(d.board.lookup(a.code,Body::truck)->ticket==a.ticket && d.board.cargo().empty());
            else CHECK(a.due==100*hz);
            return true;
        } else if (n=="pick_spread") {
            std::set<unsigned> chosen;
            for (unsigned i=1;i<=128;++i) {
                unsigned draw=i;
                chosen.insert(d.choose(v,1,0,draw)->code);
            }
            CHECK(chosen.size()==4);
            return true;
        } else return false;
        CHECK(!d.choose(v,1,0,seed));
        return true;
    }
    CHECK(!Haul::load(card,r,0));
    return true;
}

bool career(Name n) {
    if (n.substr(0,5)!="life_") return false;
    Stand s;
    auto d=s.desk();
    auto g=s.start();
    if (n=="life_reassign") return !g.dispatch(2,2,s.f,7);
    if (n=="life_player") return !g.dispatch(1,2,s.f,8);
    if (n=="life_id") return !g.dispatch(13,2,s.f,8);
    if (n=="life_city") return !g.dispatch(3,11,s.f,8);
    if (n=="life_empty") return !Employment::start(s.f[0],capital)->dispatch(2,1,s.f,8);
    if (n=="life_pause") return g.wait(0,s.f,&d) && !courier(g).run && courier(g).ready==1;
    if (n=="life_silent") return g.wait(100,s.f) && !courier(g).run && !g.carriers(s.f)[0].occupied;
    if (n=="life_retry") {
        d.plan={};
        CHECK(g.wait(1,s.f,&d) && courier(g).ready==1+DepotBoard::period);
        auto ok=s.desk();
        return g.wait(DepotBoard::period-1,s.f,&ok) && !courier(g).run && g.wait(1,s.f,&ok) && courier(g).run;
    }
    if (n=="life_pair" || n=="life_sides" || n=="life_double" || n=="life_order") {
        CHECK(g.dispatch(3,1,s.f,42) && g.wait(1,s.f,&d));
        if (n=="life_pair") return courier(g).run->ticket==courier(g,3).run->ticket;
        if (n=="life_sides") return g.carriers(s.f)[0].occupied && g.carriers(s.f)[1].occupied;
        auto previous=g;
        CHECK(g.wait(finish_at,s.f,&d) && courier(g).delivered==1 && courier(g,3).delivered==1);
        if (n=="life_double") return driver(g).cash==driver(g,3).cash && driver(g).cash>Competition::starting_cash;
        auto fresh=s.desk();
        CHECK(previous.wait(finish_at-1,s.f,&fresh) && previous.wait(1,s.f,&fresh));
        return previous.save({})==g.save({});
    }
    if (n=="life_timeout" || n=="life_nopay" || n=="life_tie") {
        for (auto& town:s.map.metres) town[0].fill((n=="life_tie" ? finish_at : finish_at-1)/12.);
        CHECK(g.wait(1,s.f,&d));
        const auto due=courier(g).run->due;
        CHECK(g.wait(due-1,s.f) && !courier(g).run);
        if (n=="life_tie") return courier(g).delivered==1 && driver(g).cash>Competition::starting_cash;
        if (n=="life_nopay") return driver(g).cash<Competition::starting_cash && !driver(g).licences.count();
        return courier(g).expired==1 && courier(g).town==1 && !courier(g).delivered;
    }
    CHECK(g.wait(1,s.f,&d) && courier(g).run);
    const auto first=courier(g).run.value();
    if (n=="life_start") return g.now()==1 && !first.travel && first.code/100==1 && g.supply()==1357;
    if (n=="life_busy") return g.carriers(s.f)[0].occupied && !g.carriers(s.f)[1].occupied;
    if (n=="life_roster") {
        auto ranks=select_carriers(s.specs,s.f,g.carriers(s.f),item,{1000,2500},42);
        return !ranks.empty() && std::none_of(ranks.begin(),ranks.end(),[](auto& a){return a.carrier==2;});
    }
    if (n=="life_hire") return g.invite(2,{s.f[0],fee}) && g.hire(2)==HireStatus::busy;
    if (n=="life_desk" || n=="life_future" || n=="life_profile") {
        auto bad=s.desk(42,n=="life_profile"?0:n=="life_desk"?2222:1357);
        if (n=="life_future") CHECK(bad.board.advance(2));
        const auto before=g.save({});
        return !g.wait(10,s.f,&bad) && g.save({})==before;
    }
    if (n=="life_bankrupt") {
        CHECK(g.post(-capital-1) && g.wait(2000,s.f));
        return g.debt().bankrupt && g.now()==962 && courier(g).run->travel==step*961;
    }
    if (n=="life_overflow") return !g.wait(last,s.f) && !courier(g).run->travel;
    if (n=="life_near") {
        CHECK(g.wait(123,s.f,&d,&origin));
        auto resumed=s.copy(g);
        CHECK(g.wait(234,s.f,&d,&origin) && resumed.wait(234,s.f,nullptr,&origin));
        return resumed.save({})==g.save({}) && courier(g).run->motion.ticks==357;
    }
    if (n=="life_invalid") {
        const Location bad{1.e7,0,0};
        return !g.wait(10,s.f,&d,&bad) && !courier(g).run->travel;
    }
    if (n=="life_expense") return g.wait(1080,s.f) && driver(g).cash==Competition::starting_cash-500000;
    if (n=="life_fractions") {
        auto a=s.copy(g);
        for (unsigned j=0;j<21;++j) CHECK(a.wait(17,s.f));
        return g.wait(357,s.f) && g.save({})==a.save({});
    }
    if (n=="life_edge") return g.wait(finish_at-1,s.f) && !courier(g).delivered && driver(g).cash<Competition::starting_cash;
    auto a=s.copy(g);
    CHECK(g.wait(finish_at,s.f,&d) && !courier(g).run && courier(g).delivered==1);
    const auto after=driver(g).cash;
    if (n=="life_earned") return after==Competition::starting_cash-770000+std::llround(first.rate*1.e6);
    if (n=="life_prize") return driver(g).licences.count()==1 && g.competition()->wins.at(2)==1;
    if (n=="life_release") return !g.carriers(s.f)[0].occupied && courier(g).ready==g.now()+1;
    if (n=="life_once") return g.wait(2*finish_at,s.f) && after==driver(g).cash && courier(g).delivered==1;
    if (n=="life_replay") {
        auto fresh=s.desk();
        CHECK(a.wait(13,s.f,&fresh));
        auto loaded=s.copy(a);
        return loaded.wait(finish_at-13,s.f,&fresh) && loaded.save({})==g.save({});
    }
    if (n=="life_next") return g.wait(1,s.f,&d) && courier(g).run->code/100==first.target;
    if (n=="life_multi") return g.wait((finish_at+1)*2,s.f,&d) && courier(g).delivered==3 &&
                                 g.competition()->wins.at(2)==3 && driver(g).licences.count()==4;
    if (n=="life_chain") {
        auto fresh=s.desk();
        CHECK(g.wait(3*finish_at,s.f,&d) && a.wait(4*finish_at,s.f,&fresh));
        return a.save({})==g.save({});
    }
    return false;
}

Delivery short_race(const Stand& s,Money opening,unsigned count=1) {
    auto v=s.specs.front();
    std::vector<Entrant> grid{{v,10*hz,Location{10,0,0},{},0,2}};
    if (count==2) grid.push_back({v,1,Location{147,0,0},{},2,3});
    auto d=job(v,opening,0,item,&grid);
    d.step(DepotAction::load);
    while (!d.finished() && d.state().tick<14000) d.step();
    CHECK(d.success() && d.race()->handoff().size()==1 && d.race()->handoff()[0].carrier==2);
    return d;
}

bool handoff(Name n) {
    if (n.substr(0,5)!="race_") return false;
    Stand s;
    auto g=s.start(0);
    if (n=="race_live" || n=="race_board" || n=="race_overlap") {
        auto desk=s.desk();
        desk.plan=[](unsigned code,unsigned target) {
            auto r=path(code,target);
            r.marks.back()={{900,0,0},900000};
            r.receiver->centre[0]=900;
            return r;
        };
        auto both=short_race(s,capital,2);
        if (n=="race_board") {
            CHECK(desk.board.advance(45));
            return !g.receive(both,&s.f,&desk) && !g.now() && g.haulers().empty();
        }
        CHECK(g.receive(both,&s.f,&desk));
        if (n=="race_live") return courier(g,3).run && courier(g,3).run->ticket && g.supply()==1357 &&
                                  courier(g,3).run->travel>0 && courier(g,3).delivered>0;
        return courier(g,2).run && courier(g,2).run->travel==0 && courier(g,3).run &&
               courier(g,3).run->code/100==courier(g,2).run->target;
    }
    if (n=="race_staff" || n=="race_block" || n=="race_wages" || n=="race_staff_paid" || n=="race_restore") {
        g=Employment::start(s.f[0],capital).value();
        earn(g);
        CHECK(g.open_competition(s.f,42));
        CHECK(g.invite(2,{s.f[0],fee,0,0,true}) && g.hire(2)==HireStatus::hired);
        const auto v=s.specs.front();
        std::vector<Entrant> grid{{v,10*hz,Location{10,0,0},{},0,2}};
        auto staff=job(v,owner(g).cash,g.consecutive_wins(),item,&grid);
        staff.step(DepotAction::load);
        while (!staff.finished() && staff.state().tick<14000) staff.step();
        CHECK(staff.success() && g.receive(staff,&s.f) && courier(g).run);
        const auto balance=owner(g).cash;
        const auto credit=g.roster().find(2)->credit;
        const auto rival=driver(g).cash;
        if (n=="race_staff") return g.carriers(s.f).front().occupied && g.carriers(s.f).front().account==2;
        if (n=="race_block") return g.dismiss(2).status==ReleaseStatus::declined;
        if (n=="race_wages") return g.wait(20,s.f) && g.roster().find(2)->credit<credit && owner(g).cash<balance;
        auto reading=s.copy(g);
        CHECK(g.wait(3000,s.f) && courier(g).delivered==1);
        if (n=="race_restore") return reading.wait(120,s.f) && reading.wait(2880,s.f) && reading.save({})==g.save({});
        return owner(g).cash>balance && driver(g).cash==rival && g.dismiss(2).status==ReleaseStatus::released;
    }
    auto road=short_race(s,capital,n=="race_pair" ? 2 : 1);
    if (n=="race_late") CHECK(road.finish_race() && road.race()->complete());
    CHECK(g.receive(road,&s.f));
    const auto& r=road.race()->handoff().at(0);
    const auto h=*courier(g).run;
    auto before=driver(g).cash;
    auto continuing=h;
    const auto duration=continuing.advance(road.deadline()-g.now()).value();
    CHECK(continuing.arrived && duration>1);
    if (n=="race_cut") return h.cab.x==r.cab.x && h.cab.y==r.cab.y && !h.travel && h.due==road.deadline();
    if (n=="race_late") return h.cab.x==r.cab.x && h.cab.x<road.race()->drivers()[0].cab.x;
    if (n=="race_pair") return courier(g,3).delivered==1 && !courier(g,3).run && driver(g,3).cash>capital/100;
    if (n=="race_debit") return before==Competition::starting_cash-*operating_cost(2,r.career_metres,false);
    if (n=="race_locked") return g.carriers(s.f).front().occupied && !g.dispatch(2,3,s.f,42);
    if (n=="race_lot") return h.rate==r.lot.rate && !h.ticket && h.quantity==r.lot.quantity && h.integrity==r.integrity;
    if (n=="race_early") return g.wait(duration-1,s.f) && courier(g).run && courier(g).run->progress<h.arrival_mm*Haul::units;
    if (n=="race_cross") {
        auto b=s.copy(g);
        CHECK(g.wait(duration,s.f) && b.wait(duration/2,s.f));
        auto copy=s.copy(b);
        return copy.wait(duration-duration/2,s.f) && copy.save({})==g.save({});
    }
    if (n=="race_again") {
        auto d=job(s.specs[0],owner(g).cash,g.consecutive_wins(),item);
        d.step(DepotAction::load);
        while (!d.finished() && d.state().tick<14000) d.step();
        return d.success() && g.receive(d,&s.f) && courier(g).delivered==1 && !courier(g).run;
    }
    CHECK(g.wait(duration,s.f) && !courier(g).run);
    if (n=="race_paid") return driver(g).cash==before+std::llround(r.lot.rate*1.e6)-*operating_cost(2,continuing.metres(),false);
    if (n=="race_award") return !driver(g).licences.count() && !g.competition()->wins.count(2);
    if (n=="race_owner") return owner(g).cash==road.balance_micro() && g.consecutive_wins()==1;
    if (n=="race_free") return !g.carriers(s.f).front().occupied && courier(g).town==2;
    if (n=="race_chain") {
        auto desk=s.desk();
        return g.wait(1,s.f,&desk) && courier(g).run && courier(g).run->ticket && courier(g).run->code/100==2;
    }
    return false;
}

bool file(Name n) {
    if (n.substr(0,5)!="file_") return false;
    Stand s;
    auto d=s.desk();
    auto g=s.start();
    if (n=="file_waiting") return s.copy(g).save({})==g.save({});
    CHECK(g.wait(90,s.f,&d));
    auto data=g.save({});
    CHECK(data[4]==11 && s.copy(g).save({})==data);
    const auto put=[&](unsigned at,unsigned value){
        for (unsigned i=0;i<4;++i,value>>=8) data.at(at+i)=static_cast<std::uint8_t>(value);
    };
    base::Reader header({data.data()+20,4});
    const auto extra=*header.u32_le()+24;
    const auto row=extra+4+12;
    const auto job=row+32;
    if (n=="file_short") put(extra,12);
    else if (n=="file_long") put(extra,0xffffffff);
    else if (n=="file_profile") put(extra+4,0);
    else if (n=="file_empty") put(extra+12,0);
    else if (n=="file_count") put(extra+12,51);
    else if (n=="file_owner") put(row,1);
    else if (n=="file_foreign") put(row,99);
    else if (n=="file_town") put(row+4,11);
    else if (n=="file_wrong") put(row+4,2);
    else if (n=="file_ready") put(row+8,1);
    else if (n=="file_future") put(row+20,91);
    else if (n=="file_active") put(row+28,2);
    else if (n=="file_code") put(job,100);
    else if (n=="file_target") put(job+4,1);
    else if (n=="file_cargo") put(job+8,65536);
    else if (n=="file_marks") put(job+12,0xffffffff);
    else if (n=="file_solo") put(job+12,1);
    else if (n=="file_due") put(job+24,90);
    else if (n=="file_progress") put(job+36,0x7fffffff);
    else if (n=="file_travel") put(job+44,0x7fffffff);
    else if (n=="file_nan") put(job+52,0x7ff80000);
    else if (n=="file_price") put(job+52,0);
    else if (n=="file_loss") put(job+68,0x40000000);
    else if (n=="file_speed") put(job+84,0x7ff00000);
    else if (n=="file_xyz") put(job+92,0x7ff00000);
    else if (n=="file_yaw") put(job+116,0x7ff00000);
    else if (n=="file_area") put(job+164,0);
    else if (n=="file_mode") put(job+200,3);
    else if (n=="file_band") put(job+208,1);
    else if (n=="file_odometer") put(job+232,5);
    else if (n=="file_coord") put(job+236,0xffffffff);
    else if (n=="file_still") put(job+248,1000000000);
    else if (n=="file_receiver") put(job+248,1000100000);
    else if (n=="file_crc") put(row+16,321);
    else return false;
    if (n!="file_crc") put(static_cast<unsigned>(data.size()-4),detail::checksum({data.data(),data.size()-4}));
    CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({data.data(),data.size()},{},s.f)));
    return true;
}

bool check(Name n) { return road(n) || choice(n) || career(n) || handoff(n) || file(n); }

int survey(const char* root,const char* goods,const char* vehicles,const char* folder) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto map=std::get<DepotMap>(assets::depot_map(dir,c));
    const auto pool=drivers(f);
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    const auto& truck=c.vehicles.at(f[72].slot);
    auto good=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(good!=products.end());
    const auto route=[&](unsigned code,unsigned target) {
        Order o;
        o.from=depot_code(code); o.to=depot_code(100*target);
        o.bill=Waybill{good->key,truck.slot,0,1000000000,1000000,0,0,*good};
        auto r=std::get<Itinerary>(assets::plan(c,o,inputs.edition));
        CHECK(connect_depots(r,map));
        return r;
    };
    // Price from TECH, merchandise and WAY independently of the observed
    // quantity, amount, journey length and time allowance.
    unsigned clock_ticks=0;
    for (unsigned j=0;j<2;++j) {
        CHECK(std::cin>>clock_ticks);
        auto r=path();
        r.marks.back()={{2000,0,0},2000000};
        r.receiver->centre[0]=2000;
        auto h=Stand{}.haul();
        h.road=r;
        CHECK(h.rebuild() && h.advance(clock_ticks)==clock_ticks && !h.arrived);
        for (const auto& actor:pool) {
            const auto debit=operating_cost(f.at(actor.variant).ai_cost_factor,h.metres(),false);
            CHECK(debit);
            std::cout<<"m "<<j<<' '<<actor.id<<' '<<clock_ticks<<' '<<h.travel<<' '<<*debit<<'\n';
        }
    }
    unsigned id=0,gate=0,target=0,cargo=0;
    while (std::cin>>id>>gate>>target>>cargo) {
        const auto v=pool.at(id-2).variant;
        auto& product=products.at(cargo);
        Posting post{gate,target,product.body,product,0,200,7};
        auto terms=depot_quote(map,c.vehicles.at(f.at(v).slot),post);
        CHECK(terms);
        auto h=Haul::load({post,*terms},route(gate,target),0);
        CHECK(h);
        std::cout<<"b "<<id<<' '<<v<<' '<<gate<<' '<<target<<' '<<cargo<<' '
                 <<std::llround(h->quantity*1.e6)<<' '<<std::llround(h->rate*1.e6)<<' '
                 <<std::llround(terms->seconds*1000)<<' '<<std::llround(map.leg(gate,target)->load_m*1000)<<'\n';
    }
    CHECK(std::cin.eof());
    for (unsigned a=0;a<11;++a) for (unsigned k=1;k<=4;++k) for (unsigned b=0;b<11;++b) if (a!=b) {
        const auto code=100*a+k;
        auto r=route(code,b);
        Posting p{code,b,good->body,*good,0,200,7};
        auto h=Haul::load({p,depot_quote(map,truck,p).value()},r,0);
        if (!h) std::cerr<<"route "<<code<<' '<<b<<' '<<r.marks.size()<<'\n';
        CHECK(h);
        if (k==1 && b==(a+1)%11) {
            auto local=*h;
            const auto here=local.road.marks.front().xyz;
            const auto used=local.advance(90*hz,&here);
            CHECK(used && local.motion.entries==1 && local.motion.exits==1 && local.progress>900000*Haul::units);
            std::cout<<"l "<<a<<' '<<local.motion.entries<<' '<<local.motion.exits<<' '<<local.motion.ticks<<' '
                     <<local.progress<<' '<<local.travel<<'\n';
        }
        const auto marks=h->road.marks.size();
        const auto ticks=(h->arrival_mm*Haul::units+step-1)/step;
        CHECK(ticks>1 && ticks<h->due && h->advance(ticks-1)==ticks-1 && !h->arrived && !h->payment());
        const auto prior=h->cab;
        CHECK(h->advance(1)==1 && h->arrived && crosses(*r.receiver,prior,h->cab));
        CHECK(h->payment()==std::llround(h->rate*1.e6));
        std::cout<<"p "<<code<<' '<<b<<' '<<r.marks.size()<<' '<<marks<<' '<<h->arrival_mm<<' '<<ticks<<' '
                 <<h->due<<' '<<h->payment()<<'\n';
    }
    auto g=Employment::start(f[64],capital).value();
    const auto& zil=c.vehicles.at(f[64].slot);
    std::vector<Entrant> grid{{truck,14*hz,Location{10,0,0},{},72,18}};
    auto road=job(zil,capital,0,*good,&grid);
    road.step(DepotAction::load);
    while (!road.finished() && road.state().tick<14000) road.step();
    CHECK(road.success() && road.place()==1 && g.receive(road,&f));
    const auto& h=*courier(g,18).run;
    const auto bytes=g.save(inputs);
    CHECK(!bytes.empty() && driver(g,18).cash<Competition::starting_cash);
    std::ofstream out(std::filesystem::u8path(folder)/"handoff.rhtc",std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    out.close();
    CHECK(out);
    std::cout<<"r "<<g.now()<<' '<<h.arrival_mm<<' '<<driver(g,18).cash<<' '<<std::llround(h.rate*1.e6)<<' '
             <<std::llround(h.quantity*1.e6)<<' '<<h.due<<' '<<std::llround(truck.ai_cost_factor*1.e9)<<'\n';
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==6 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5]);
    return atomic_main(argc,argv,check);
}
