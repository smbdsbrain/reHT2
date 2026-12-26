#include "population_stand.hpp"
#include "train_stand.hpp"
#include <reht2/session/trip.hpp>

#include <reht2/assets/atlas.hpp>
#include <reht2/sim/hitch.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/session/road_fleet.hpp>

namespace {
using namespace population_stand;

bool paint(Name n) {
    formats::Res res;
    res.materials={"red tex 1 par 3","blue tex 2 par 4","green tex 3 par 2","gold tex 4"};
    const auto at=[&](unsigned i,unsigned v){return std::get<unsigned>(assets::paint_slot(res,i,v));};
    if (n=="base") CHECK(at(0,0)==0);
    else if (n=="first") CHECK(at(0,1)==2);
    else if (n=="second") CHECK(at(0,2)==1);
    else if (n=="third") CHECK(at(0,3)==3);
    else if (n=="fourth") CHECK(at(0,4)==3);
    else if (n=="fifth") CHECK(at(0,5)==3);
    else if (n=="static") CHECK(at(3,3)==3);
    else if (n=="offset") CHECK(at(2,2)==3);
    else if (n=="space") { res.materials[0]="\tname  \tpar\t 4   "; CHECK(at(0,1)==3); }
    else if (n=="name") { res.materials[0]="par tex 3"; CHECK(at(0,2)==0); }
    else if (n=="part") { res.materials[0]="x parallel 2"; CHECK(at(0,1)==0); }
    else if (n=="range") CHECK(assets::paint_slot(res,4,0).index());
    else if (n=="excess") CHECK(assets::paint_slot(res,0,6).index());
    else {
        if (n=="zero") res.materials[0]="x par 0";
        else if (n=="dangling") res.materials[0]="x par";
        else if (n=="bad") res.materials[0]="x par 5";
        else if (n=="double") res.materials[0]="x par 2 par 3";
        else if (n=="self") res.materials[0]="x par 1";
        else if (n=="loop") res.materials[1]="x par 1";
        else if (n=="suffix") res.materials[0]="x par 2b";
        else if (n=="negative") res.materials[0]="x par -1";
        else if (n=="huge") res.materials[0]="x par 4294967297";
        else return false;
        CHECK(assets::paint_slot(res,0,3).index());
    }
    return true;
}

bool lod(Name n) {
    using assets::fleet_level;
    if (n=="park") CHECK(fleet_level(0)==0);
    else if (n=="near") CHECK(fleet_level(44.999)==0);
    else if (n=="cut") CHECK(fleet_level(45)==1);
    else if (n=="middle") CHECK(fleet_level(109.999)==1);
    else if (n=="far") CHECK(fleet_level(110)==2);
    else if (n=="stay") CHECK(fleet_level(49.99,0)==0);
    else if (n=="leave") CHECK(fleet_level(50,0)==1);
    else if (n=="approach") CHECK(fleet_level(40,1)==1);
    else if (n=="enter") CHECK(fleet_level(39.99,1)==0);
    else if (n=="hold") CHECK(fleet_level(119.99,1)==1);
    else if (n=="depart") CHECK(fleet_level(120,1)==2);
    else if (n=="reverse") CHECK(fleet_level(100,2)==2);
    else if (n=="return") CHECK(fleet_level(99.99,2)==1);
    else if (n=="jump") CHECK(fleet_level(145,0)==2 && fleet_level(30,2)==0);
    else if (n=="jitter") {
        unsigned close=0,far=2;
        for (auto k:{-3,3,-2,2,-1,1}) {
            close=fleet_level(45+k,close);
            far=fleet_level(110+k,far);
            CHECK(!close && far==2);
        }
    } else return false;
    return true;
}

bool rig(Name n) {
    World w;
    auto d=w.desk();
    auto& head=w.f[28];
    auto& dry=w.f[50];
    auto& bulk=w.f[51];
    const auto& tank=w.f[48];
    unsigned seed=42;
    const auto run=[&]{return d.choose(head,1,0,seed,&dry);};
    const auto oil=[&]{return d.choose(tank,12,0,seed,&bulk);};
    const auto v=d.vehicle(head,&dry).value();
    if (n=="mass") CHECK(v.mass_kg==w.specs[1].mass_kg+w.specs[2].mass_kg);
    else if (n=="brake") CHECK(v.brake_power_raw==w.specs[1].brake_power_raw+w.specs[2].brake_power_raw);
    else if (n=="volume") CHECK(v.capacity.m3==4. && v.capacity.kg==1000);
    else if (n=="type") CHECK(v.body==Body::truck && v.attached==TrailerBody::general && v.slot==1);
    else if (n=="source") CHECK(w.specs[1].body==Body::none && w.specs[1].attached==TrailerBody::none);
    else if (n=="tanker") CHECK(d.vehicle(tank,&bulk)->attached==TrailerBody::tanker);
    else if (n=="bare") CHECK(!d.choose(head,1,0,seed));
    else if (n=="foreign") CHECK(!d.vehicle(head,&bulk));
    else if (n=="double") CHECK(!d.vehicle(dry,&bulk));
    else if (n=="pickup") CHECK(!d.vehicle(w.f[0],&dry));
    else if (n=="rear") { dry.slot=99; CHECK(!d.vehicle(head,&dry)); }
    else if (n=="front") { head.slot=99; CHECK(!d.vehicle(head,&dry)); }
    else if (n=="badbody") { w.specs[2].body=Body::car; CHECK(!run()); }
    else if (n=="badtype") { w.specs[2].trailer_type_raw=4; CHECK(!run()); }
    else if (n=="tankflag") { bulk.tanker=false; CHECK(!oil()); }
    else if (n=="dryflag") { dry.tanker=true; CHECK(!run()); }
    else if (n=="wrongbay") CHECK(!d.choose(tank,1,0,seed,&bulk));
    else if (n=="wrongfuel") CHECK(!d.choose(head,12,0,seed,&dry));
    else if (n=="buyer") CHECK(!d.choose(tank,first_buyer,0,seed,&bulk));
    else if (n=="blocked") CHECK(!d.choose(head,1,0,seed,&dry,30) && seed==42);
    else if (n=="last") CHECK(d.choose(head,1,0,seed,&dry,14)->code==104);
    else if (n=="blocked_oil") CHECK(!d.choose(tank,11,0,seed,&bulk,2));
    else if (n=="load") CHECK(run()->quantity==13.6);
    else if (n=="fuel") CHECK(oil()->cargo==1);
    else if (n=="station") CHECK(fuel_target(oil()->target));
    else if (n=="terminal") CHECK(oil()->code==1201);
    else if (n=="tariff") {
        auto r=oil().value();
        CHECK(r.rate==d.board.preview(w.map,d.vehicle(tank,&bulk).value(),1201)->terms.lot.rate);
    } else if (n=="expired") { auto r=oil().value(); CHECK(!r.valid(r.due)); }
    else if (n=="tag") { auto r=oil().value(); r.ticket=0; CHECK(!r.valid(0)); }
    else if (n=="mistarget") { auto r=oil().value(); r.target=8; CHECK(!r.valid(0)); }
    else if (n=="badgate") { auto r=oil().value(); ++r.code; CHECK(!r.valid(0)); }
    else if (n=="misload") { auto r=run().value(); r.target=19; CHECK(!r.valid(0)); }
    else if (n=="delivery") {
        auto r=oil().value();
        CHECK(!r.payment() && r.advance(1700) && r.arrived && r.payment()>0);
    } else if (n=="spill") {
        auto r=oil().value();
        r.integrity=0;
        CHECK(r.payment()<0);
    } else if (n=="split") {
        auto r=oil().value(),q=r;
        CHECK(q.advance(700) && r.advance(200) && r.advance(500));
        CHECK(q.progress==r.progress && q.valid(700));
    } else return false;
    return true;
}

bool market(Name n) {
    World w;
    const auto now=3000u*hz;
    auto& p=w.places;
    auto m=Market::place(p,w.f,100,{{40,0,0},{41,1,now+1}}).value();
    const auto refill=[&](std::vector<unsigned> idle){m.replenish(now,std::move(idle),{1,1,1,2});};
    const auto waiting=[&]{
        std::set<unsigned> ids;
        for (const auto& s:m.stands()) if (s.hire_until) CHECK(ids.insert(s.variant).second);
        return ids;
    };
    if (n=="empty") { refill({}); CHECK(m.stands().size()==4 && waiting().size()==1); }
    else if (n=="duplicate") { refill({1,1}); CHECK(waiting().size()==1); }
    else if (n=="invalid") { refill({52,51,50,100}); CHECK(waiting().size()==1); }
    else if (n=="next") { refill({1,2,2,99}); CHECK(waiting().size()==2 && waiting().count(2)); }
    else if (n=="remove") { CHECK(m.remove(41)); refill({3,4}); CHECK(waiting().size()==2 && !waiting().count(1)); }
    else if (n=="ordered") {
        CHECK(m.deliver(p.back().node,8));
        refill({2});
        m.visit(now+2000*hz,{-9000,-9000,0});
        CHECK(m.stands()[2].ordered && m.stands()[2].variant==8 && m.stands().size()==6);
    } else if (n=="bought") {
        CHECK(m.remove(40));
        refill({2});
        CHECK(m.stands().size()==5 && m.stands()[1].site.kind==SiteKind::market);
    } else if (n=="used") { refill({2}); CHECK(m.stands()[2].site.kind==SiteKind::used); }
    else if (n=="rare") {
        refill({2});
        const auto k=m.stands()[3].site.kind;
        CHECK(k==SiteKind::hidden || k==SiteKind::stolen);
    } else if (n=="open") {
        refill({4});
        std::set<unsigned> nodes;
        for (const auto& s:m.stands()) CHECK(s.site.enabled && nodes.insert(s.site.node).second);
    } else if (n=="balanced") { refill({2}); CHECK(m.stands().back().site.district>1); }
    else if (n=="duration") {
        refill({2});
        const auto t=m.stands().back().hire_until-now;
        CHECK(t>=1200*hz && t<2700*hz && t%hz==0);
    } else if (n=="second") {
        refill({2}); const auto seed=m.seed(); refill({3,4});
        CHECK(m.seed()==seed && m.stands().size()==5);
    } else if (n=="full") {
        auto limited=Market::place(sites(1),w.f,1,{}).value();
        limited.replenish(now,{9});
        CHECK(limited.stands().size()==1);
    } else if (n=="overflow") {
        const auto seed=m.seed();
        m.replenish(std::numeric_limits<std::uint64_t>::max(),{2});
        CHECK(m.stands().size()==2 && m.seed()==seed);
    } else if (n=="vacate") {
        CHECK(!m.release({41,1,now+1},now) && m.release({41,1,now+1},now+1));
        refill({2,3});
        CHECK(!waiting().count(1) && waiting().size()==2);
    } else if (n=="protected") {
        refill({2});
        const auto& s=m.stands().front();
        const auto initial=s.variant;
        m.visit(now,s.site.position);
        CHECK(s.variant==initial && s.refresh<now);
    } else if (n=="repeat") {
        auto other=m;
        refill({3,5});
        other.replenish(now,{3,5},{1,1,1,2});
        CHECK(other.seed()==m.seed() && other.stands().back().site.node==m.stands().back().site.node);
    } else return false;
    return true;
}

unsigned active(const Employment& g) {
    unsigned count=0;
    for (const auto& h:g.haulers()) if (h.second.run) ++count;
    return count;
}
bool opening(Name n) {
    World w;
    auto g=w.start(false);
    if (n=="market") { auto empty=Employment::start(w.f[0],capital).value(); CHECK(!empty.launch(w.f,42)); }
    else if (n=="firm") {
        auto empty=Employment::start(w.f[0],capital).value();
        CHECK(empty.populate(w.places,w.f,42) && !empty.launch(w.f,42));
    } else if (n=="badlink") { w.f[28].trailers={62}; CHECK(!g.launch(w.f,42) && !g.populated()); }
    else if (n=="tractor") { w.f[28].trailers={42}; CHECK(!g.launch(w.f,42)); }
    else if (n=="missing") { w.f[28].trailers={}; CHECK(!g.launch(w.f,42)); }
    else if (n=="legacy") CHECK(!w.copy(g).populated() && g.save({})[4]==10);
    else if (n=="oldwait") { auto d=w.desk(); CHECK(g.wait(2,w.f,&d) && g.haulers().empty()); }
    else {
        const auto total=g.table(w.f)->total;
        CHECK(g.launch(w.f,42));
        if (n=="repeat") CHECK(!g.launch(w.f,45) && g.population_seed(0)==42);
        else if (n=="seed") CHECK(w.copy(g).population_seed(456)==42);
        else if (n=="zero") CHECK(w.copy(w.start(true,0)).population_seed(123)==0);
        else if (n=="count") CHECK(g.haulers().size()==30 && !active(g));
        else if (n=="drivers") CHECK(g.carriers(w.f).size()==50);
        else if (n=="waiting") {
            unsigned count=0;
            for (const auto& c:g.carriers(w.f)) if (c.occupied) { ++count; CHECK(!g.haulers().count(c.id)); }
            CHECK(count==20);
        } else if (n=="stand") CHECK(g.market()->stands().size()==55);
        else if (n=="mass") CHECK(g.table(w.f)->total==total);
        else if (n=="rear") CHECK(g.trailer(28)->id==50 && g.trailer(46)->id==51);
        else if (n=="solo") CHECK(!g.trailer(1) && !g.trailer(51));
        else if (n=="attached") {
            auto k=w.copy(g);
            for (unsigned i=28;i<50;++i) CHECK(k.trailer(i)->id==g.trailer(i)->id);
        } else if (n=="ready") {
            for (const auto& h:g.haulers()) CHECK(h.second.ready==1 && h.second.town<11);
        } else if (n=="town") {
            std::set<unsigned> towns;
            for (const auto& h:g.haulers()) towns.insert(h.second.town);
            CHECK(towns.size()==11);
        } else if (n=="seeds") {
            std::set<unsigned> ids;
            for (const auto& h:g.haulers()) CHECK(ids.insert(h.second.seed).second);
        } else if (n=="duplicate") CHECK(!g.dispatch(g.haulers().begin()->first,1,w.f,42));
        else if (n=="version") CHECK(g.save({})[4]==15 && w.copy(g).populated());
        else if (n=="short") { auto b=g.save({}); CHECK(!valid_company_file({b.data(),b.size()-1})); }
        else if (n=="checksum") { auto b=g.save({}); b[16]^=1; CHECK(!valid_company_file({b.data(),b.size()})); }
        else if (n=="nested") {
            auto b=g.save({});
            b[12]=15;
            const auto v=session::detail::checksum({b.data(),b.size()-4});
            for (unsigned i=0;i<4;++i) b[b.size()-4+i]=static_cast<std::uint8_t>(v>>(8*i));
            CHECK(!valid_company_file({b.data(),b.size()}));
        } else if (n=="new_seed") CHECK(w.start(true,1).save({})!=g.save({}));
        else if (n=="stable") CHECK(w.start().save({})==g.save({}));
        else return false;
    }
    return true;
}

bool work(Name n) {
    World w;
    auto g=w.start();
    auto d=w.desk();
    const auto initial=g.save({});
    if (n=="paused") { CHECK(g.wait(0,w.f) && initial==g.save({})); return true; }
    if (n=="unplanned") { CHECK(g.wait(1,w.f) && !active(g)); return true; }
    if (n=="retry") {
        d.plan={};
        CHECK(g.wait(1,w.f,&d) && !active(g));
        d.plan=path;
        CHECK(g.wait(DepotBoard::period-1,w.f,&d) && !active(g));
        CHECK(g.wait(1,w.f,&d) && active(g)==27);
        return true;
    }
    if (n=="stale") {
        CHECK(d.board.advance(1) && !g.wait(1,w.f,&d) && g.save({})==initial);
        return true;
    }
    if (n=="rotate" || n=="split_rotate") {
        const auto entries=g.market()->stands();
        const auto at=std::min_element(entries.begin()+35,entries.end(),[](auto& a,auto& b){return a.hire_until<b.hire_until;});
        const auto end=(at->hire_until+Competition::interval-1)/Competition::interval*Competition::interval;
        auto other=g;
        CHECK(g.wait(end-1,w.f) && g.market()->stands().size()==55);
        CHECK(g.wait(1,w.f) && g.market()->stands().size()==55);
        if (n=="rotate") {
            for (const auto& s:g.market()->stands()) CHECK(!s.hire_until || (s.hire_until>end && s.variant!=at->variant));
            CHECK(g.haulers().size()>30);
        } else CHECK(other.wait(end,w.f) && other.save({})==w.copy(g).save({}));
        return true;
    }
    CHECK(g.wait(1,w.f,&d) && active(g)==27);
    const auto id=g.haulers().begin()->first;
    const auto& j=*g.haulers().at(id).run;
    const auto cash=g.competition()->firms.find(id)->cash;
    const auto ticket=j.ticket;
    const auto target=j.target;
    if (n=="start") CHECK(!j.travel && !j.progress && j.ticket && j.due>1);
    else if (n=="balance") CHECK(owner(g).cash==capital && cash==Competition::starting_cash);
    else if (n=="reserve") {
        unsigned free=0;
        for (const auto& c:g.carriers(w.f)) if (!c.occupied) ++free;
        CHECK(free==3);
    } else if (n=="unique") {
        std::set<std::uint64_t> tickets;
        for (const auto& pair:g.haulers()) if (pair.second.run) CHECK(tickets.insert(pair.second.run->ticket).second);
    } else if (n=="match") {
        for (const auto& c:g.carriers(w.f)) if (auto h=g.haulers().find(c.id);h!=g.haulers().end() && h->second.run) {
            const auto* rear=g.trailer(c.variant);
            CHECK(c.occupied && bool(rear && rear->tanker)==oil_gate(h->second.run->code));
        }
    } else if (n=="occupied") CHECK(w.copy(g).haulers().size()==30);
    else if (n=="progress") {
        CHECK(g.wait(120,w.f,&d));
        for (const auto& h:g.haulers()) if (h.second.run) CHECK(h.second.run->travel==120*Haul::step_units);
    } else if (n=="expense") {
        CHECK(g.wait(120,w.f,&d) && g.competition()->firms.find(id)->cash<cash && owner(g).cash==capital);
    } else if (n=="preserve") {
        CHECK(g.wait(500,w.f,&d));
        auto other=w.copy(g);
        CHECK(other.haulers().at(id).run->ticket==ticket && other.haulers().at(id).run->travel>0);
    } else if (n=="deadline") {
        CHECK(g.wait(600,w.f,&d) && w.copy(g).haulers().at(id).run->due>600);
    } else if (n=="arrival" || n=="salary" || n=="again") {
        const auto ticks=(j.arrival_mm*Haul::units+Haul::step_units-1)/Haul::step_units;
        CHECK(g.wait(ticks,w.f,&d));
        const auto& row=g.haulers().at(id);
        if (n=="arrival") CHECK(row.delivered==1 && !row.run && row.town==target && row.ready==g.now()+1);
        else if (n=="salary") CHECK(g.competition()->firms.find(id)->cash>cash && owner(g).cash==capital);
        else CHECK(g.wait(1,w.f,&d) && g.haulers().at(id).run && g.haulers().at(id).run->ticket!=ticket);
    } else if (n=="split" || n=="resume") {
        auto other=g;
        auto desk=d;
        CHECK(g.wait(3000,w.f,&d) && other.wait(200,w.f,&desk));
        if (n=="resume") other=w.copy(other);
        CHECK(other.wait(2800,w.f,&desk) && other.save({})==g.save({}));
    } else if (n=="failed") {
        const Location bad{1e8,0,0};
        const auto snapshot=g.save({});
        CHECK(!g.wait(2,w.f,&d,&bad) && g.save({})==snapshot);
    } else if (n=="unlicensed") {
        const auto& s=g.market()->stands().back();
        CHECK(g.hire_here(s.site.position,w.f,fee)==HireStatus::no_licence);
        CHECK(g.market()->stands().size()==55 && active(g)==27);
    } else return false;
    return true;
}

bool terminal(Name n) {
    World w;
    train_stand::Rig kit;
    kit.a.slot=kit.front.slot=1;
    kit.b.slot=kit.rear.slot=3;
    kit.b.trailer_type_raw=3;
    w.specs[1]=kit.a;
    w.specs[3]=kit.b;
    auto train=kit.pair();
    auto desk=w.desk();
    const auto& post=*desk.board.lookup(1201,Body::truck);
    const unsigned target=post.target*100;
    w.map.sites={{17,1201,{{},1,0,10,10,3,1201},10,true}};
    w.map.pumps={{14,target,{{100,0,0},1,0,10,7,4,target},0,true}};
    auto g=Employment::start(w.f[48],capital).value();
    CHECK(g.open_competition(w.f,42) && g.populate(w.places,w.f,42) && g.launch(w.f,42));
    Order o;
    o.from="1201"; o.to=depot_code(target);
    o.bill=Waybill{"FUEL",1,0,1000000000,static_cast<std::uint64_t>(capital),0,0,w.fuel};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{100,0,0},100000}};
    r.legs={{"lane",100000,false}};
    r.pricing=FreightDistances{1200,1200};
    CHECK(connect_depots(r,w.map));
    auto d=std::get<Delivery>(Delivery::create(o,r,train.combined()));
    CHECK(d.tow_world(train) && d.enable_race({},{}) && d.enable_fuel(.8));
    auto room=std::make_shared<RoadWindow>();
    RoadCell cell;
    cell.id=1; cell.name="lane"; cell.levels={0}; cell.level_material={1};
    room->cells={cell};
    Passage p;
    p.world=room;
    const auto x=n=="far" ? 14. : 0.;
    auto trip=Trip::create(kit.a,p,{x,0,0,0}).value();
    const std::vector<Product> goods{item,w.fuel};
    auto live=RoadFleet::begin(g,d,w.f,w.specs,goods,&desk).value();
    if (n=="far" || n=="stale") {
        CHECK(!live.join(d,trip,nullptr,post.ticket+(n=="stale" ? 1u : 0u)));
        CHECK(live.desk()->board.cargo().empty() && !d.state().cargo && !active(g));
        return true;
    }
    CHECK(live.join(d,trip,nullptr,post.ticket));
    const auto& board=live.desk()->board;
    if (n=="ticket") CHECK(board.cargo().size()==1 && board.cargo().front().post.ticket==post.ticket);
    else if (n=="quote") CHECK(board.cargo().front().terms.lot.rate==d.rate());
    else if (n=="rig") CHECK(d.train()->attached() && d.train()->tanker());
    else if (n=="buyer") CHECK(d.route().receiver->store==target && fuel_target(target/100));
    else if (n=="closed") CHECK(!live.checkpoint(d));
    else {
        const TripInput gas{{Selector::drive,1000,0}};
        CHECK(live.drive(d,trip,gas,DepotAction::load,0));
        if (n=="load") CHECK(d.state().cargo==d.order().kilograms && d.state().cargo>0);
        else if (n=="detach") {
            CHECK(d.park_train() && !d.train()->attached() && !d.state().cargo);
            CHECK(!live.checkpoint(d) && board.cargo().front().post.ticket==post.ticket);
            CHECK(d.reattach() && d.train()->attached() && d.state().cargo==d.order().kilograms);
        } else if (n=="return") {
            CHECK(live.drive(d,trip,{},DepotAction::drop,0) && d.finished() && !d.success());
            CHECK(board.cargo().empty() && live.checkpoint(d));
        } else if (n=="finish" || n=="cash") {
            while (!d.finished() && d.state().tick<3600) CHECK(live.drive(d,trip,gas,DepotAction::none,0));
            CHECK(d.success() && board.cargo().empty());
            const auto closed=live.checkpoint(d);
            CHECK(closed && closed->now()==d.state().tick);
            if (n=="cash") CHECK(d.transaction_micro()>0 && owner(*closed).cash==d.balance_micro());
            else CHECK(d.state().received==d.order().kilograms && w.copy(*closed).populated());
        } else return false;
    }
    return true;
}

bool sample(const char* root,const char* vehicles) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto book=std::get<assets::Library>(assets::load_library(dir,"common/trucks"));
    const auto pack=std::get<assets::Package>(assets::load_package(dir,"common/trucks",2));
    const assets::Source body(book,pack,8*1024*1024);
    for (const auto& v:f) for (unsigned level=0;level<3;++level) {
        assets::Selection pick;
        pick.root=c.vehicles.at(v.slot).key;
        pick.live_lights=true;
        pick.level=level;
        pick.paint=v.color;
        const auto result=assets::bake(body,pick);
        CHECK(!result.index());
        const auto& model=std::get<VisualModel>(result);
        CHECK(model.triangles && !model.unresolved);
        std::cout << v.id << ' ' << v.slot << ' ' << level << ' ' << v.color << ' ' << model.triangles;
        for (const auto& m:model.scene.materials) std::cout << ' ' << m.slot;
        std::cout << '\n';
    }
    return true;
}

bool run(Name n) {
    const auto sep=n.find('.');
    if (sep==Name::npos) return false;
    const auto group=n.substr(0,sep),id=n.substr(sep+1);
    if (group=="paint") return paint(id);
    if (group=="lod") return lod(id);
    if (group=="rig") return rig(id);
    if (group=="market") return market(id);
    if (group=="opening") return opening(id);
    if (group=="work") return work(id);
    if (group=="terminal") return terminal(id);
    return false;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==4 && Name(argv[1])=="--sample") return sample(argv[2],argv[3]) ? 0 : 1;
    return atomic_main(argc,argv,run);
}
