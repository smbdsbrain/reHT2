#include "service_stand.hpp"
#include <reht2/session/radio.hpp>
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/variants.hpp>
#include <reht2/assets/wheels.hpp>
#include "circle_stand.hpp"
#include <reht2/session/hud.hpp>
#include <reht2/session/detail/record.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;
using namespace session;
using Name=std::string_view;
using Bytes=std::vector<std::uint8_t>;
constexpr Money unit=1000000,opening=40000*unit;
constexpr CompanyInputs inputs{12,34,56,78};
const Product stone{"STONE",0,Body::truck,5,.25,100,.8,.75};
const Product fuel{"FUEL",1,Body::truck,1000,.8,800,.89,.89,true};

VehicleSpec truck() { return service_stand::truck(); }
Variant variant(unsigned slot=0) {
    Variant v;
    v.kind=VehicleKind::lorry;
    v.price=100;
    v.trucker=true;
    v.slot=slot;
    return v;
}
Employment fresh() { return Employment::start(variant(),opening).value(); }
const Account& player(const Employment& e) { return *e.roster().find(1); }
Employment reload(const Employment& game) {
    const auto b=game.save(inputs);
    CHECK(!b.empty());
    auto copy=std::get<Employment>(Employment::load({b.data(),b.size()},inputs,{variant()}));
    CHECK(copy.save(inputs)==b);
    return copy;
}

// A two-hundred-metre approach. Only the starting point and the time of
// joining vary. Both the player and any rival have to cross the receiver.
enum class Mode { shared, solo, second, future, tanker };
Delivery leg(Money cash,VehicleSpec v,Product item,unsigned previous,Mode mode=Mode::shared,
             const Condition* wear=nullptr,const VehicleSpec* other=nullptr,const std::vector<Entrant>* field=nullptr) {
    Order o;
    o.from="0101"; o.to="0200"; o.seed=42;
    o.bill=Waybill{item.key,v.slot,0,1000000000,static_cast<std::uint64_t>(cash),0,0,item};
    Itinerary r;
    r.from=o.from; r.to=o.to;
    r.marks={{{0,0,0},0},{{200,0,0},200000}};
    r.legs={{"test",200000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{200,0,0},1,0,7.5,6,2,200};
    auto session=Delivery::create(o,std::move(r),v);
    CHECK(session.index()==0);
    auto d=std::get<Delivery>(std::move(session));
    const auto& rival=other ? *other : v;
    std::vector<Entrant> grid;
    if (mode==Mode::second) grid.push_back({rival,1,Location{160,0,0}});
    if (mode==Mode::shared || mode==Mode::future)
        grid.push_back({rival,(mode==Mode::future ? 180u : 10u)*hz,Location{10,0,0}});
    if (field) grid=*field;
    CHECK(d.enable_race({},std::move(grid),{},previous));
    if (wear) CHECK(d.resume_fuel(*wear));
    return d;
}
void finish(Delivery& d) {
    d.step(DepotAction::load);
    while (!d.finished() && d.state().tick<14000) d.step();
    CHECK(d.success() && d.race()->first_delivery() && d.state().received>0);
}
Delivery run(Employment& e,Mode mode=Mode::shared,bool consume=false) {
    auto state=e.condition().value_or(Condition{});
    auto v=truck();
    if (mode==Mode::tanker) v.attached=TrailerBody::tanker;
    auto d=leg(player(e).cash,v,mode==Mode::tanker ? fuel : stone,e.consecutive_wins(),mode,
               (consume || e.condition()) ? &state : nullptr);
    finish(d);
    const auto panel=dashboard(d,&e);
    const auto& first=*d.race()->first_delivery();
    const auto before=remaining(player(e).licences,e.now()+d.state().tick);
    CHECK(panel.licences.count==before.count+(first.driver ? 0u : first.grants));
    CHECK(e.receive(d) && player(e).cash==d.balance_micro() && player(e).licences.count()==panel.licences.count);
    CHECK(remaining(player(e).licences,e.now()).left_ticks==panel.licences.left_ticks);
    return d;
}
Employment series(unsigned n,bool consume=false) {
    auto e=fresh();
    for (unsigned i=1;i<=n;++i) {
        const auto d=run(e,Mode::shared,consume);
        CHECK(e.consecutive_wins()==i && !d.race()->first_delivery()->driver);
    }
    return e;
}

bool award(Name n) {
    if (n=="term_draw") {
        CHECK(delivery_term(1)==542*hz && delivery_term(42)==644*hz && delivery_term(43)==562*hz);
    } else if (n=="term_extremes") {
        // First draws from fresh streams are even. Check both measured
        // ends without assuming that every generator state is initial.
        CHECK(delivery_term(48)==360*hz && delivery_term(101)==718*hz);
    } else if (n=="zero") { CHECK(!victory_grants(0)); }
    else if (n=="tiers") {
        for (unsigned j=1;j<=10000;++j)
            CHECK(victory_grants(j)==std::min(3u,static_cast<unsigned>(std::sqrt(j+1.))));
    } else if (n=="overflow") {
        auto d=service_stand::trip();
        CHECK(!d.enable_race({}, {},{},win_limit) && !d.race());
    } else if (n=="tanker_pool") {
        auto v=truck(); v.attached=TrailerBody::tanker;
        CHECK(offer(v,fuel,1000) && select_rivals({v},1,fuel,{1000,2500},42).empty());
    } else if (n=="tractor_pool") {
        auto v=truck(); v.attached=TrailerBody::general;
        auto r=truck(); r.slot=2;
        CHECK(select_rivals({v,r},1,stone,{1000,2500},42)==std::vector<unsigned>{2});
    } else if (n=="tanker_grid") {
        auto v=truck(); v.attached=TrailerBody::tanker;
        auto d=leg(opening,v,fuel,0,Mode::solo);
        auto lead=offer(v,fuel,1000);
        Race world;
        CHECK(lead && !world.prepare(d.route(),fuel,*lead,{},{{v}},{},1000));
    } else if (n=="solo_bonus" || n=="fuel_bonus" || n=="future") {
        auto e=fresh();
        const auto d=run(e,n=="future" ? Mode::future : n=="fuel_bonus" ? Mode::tanker : Mode::solo);
        const auto& a=*d.race()->first_delivery();
        CHECK(d.place()==1 && !a.driver && !a.grants && !a.licence_until && !a.streak && !player(e).licences.count());
        auto v=truck();
        if (n=="fuel_bonus") v.attached=TrailerBody::tanker;
        const auto q=offer(v,n=="fuel_bonus" ? fuel : stone,1000);
        CHECK(q && d.transaction_micro()==std::llround(1.5e6*q->rate));
    } else if (n=="rival" || n=="rival_late") {
        auto d=leg(opening,truck(),stone,7,Mode::second);
        finish(d);
        const auto& race=*d.race();
        const auto& a=*race.first_delivery();
        CHECK(a.driver==1 && a.grants==1 && race.winner_licences().count()==1 && !dashboard(d).licences.count);
        const auto& r=race.drivers().front();
        if (n=="rival") { CHECK(r.transaction_micro==std::llround(r.lot.rate*1.5e6) && d.place()==2); }
        else { CHECK(d.transaction_micro()==std::llround(offer(truck(),stone,1000)->rate*1e6) && d.ahead()); }
    } else if (n=="third" || n=="eighth" || n=="seventh" || n=="second" || n=="first" || n=="limit") {
        const auto k=n=="third" ? 3u : n=="eighth" ? 8u : n=="seventh" ? 7u : n=="second" ? 2u : n=="limit" ? win_limit : 1u;
        auto d=leg(opening,truck(),stone,k-1);
        finish(d);
        const auto& a=*d.race()->first_delivery();
        const auto count=k>=8 ? 3u : k>=3 ? 2u : 1u;
        CHECK(!a.driver && a.streak==k && a.grants==count && a.tick==d.state().tick);
        CHECK(a.licence_until==a.tick+delivery_term(42) && dashboard(d).licences.count==count);
    } else if (n=="shared_bonus" || n=="same_end" || n=="late_finish" || n=="once" || n=="clock") {
        auto d=leg(opening,truck(),stone,7);
        finish(d);
        const auto& world=*d.race();
        const auto& win=*world.first_delivery();
        if (n=="shared_bonus") { CHECK(d.transaction_micro()==std::llround(offer(truck(),stone,1000)->rate*1.5e6)); }
        else if (n=="same_end") { CHECK(world.winner_licences().deadlines()==std::vector<std::uint64_t>(3,win.licence_until)); }
        else if (n=="clock") { CHECK(win.licence_until>=win.tick+360*hz && win.licence_until<win.tick+720*hz); }
        else if (n=="late_finish") {
            CHECK(d.finish_race() && world.drivers()[0].finish>win.tick);
            CHECK(world.drivers()[0].transaction_micro==std::llround(world.drivers()[0].lot.rate*1e6));
        } else {
            const auto paid=d.transaction_micro();
            for (unsigned i=0;i<5;++i) d.step();
            CHECK(paid==d.transaction_micro() && world.winner_licences().count()==3 && d.finish_race() && d.finish_race());
        }
    } else return false;
    return true;
}

bool career(Name n) {
    if (n.substr(0,4)!="job_") return false;
    if (n=="job_break" || n=="job_empty" || n=="job_fuel" || n=="job_restart") {
        auto e=series(2);
        auto d=run(e,n=="job_fuel" ? Mode::tanker : n=="job_empty" ? Mode::solo : Mode::second);
        CHECK(!e.consecutive_wins() && player(e).licences.count()==2);
        if (n=="job_restart") {
            auto next=run(e);
            CHECK(e.consecutive_wins()==1 && next.race()->first_delivery()->grants==1);
        }
    } else if (n=="job_state" || n=="job_receipt" || n=="job_after") {
        auto e=series(2);
        auto d=leg(player(e).cash,truck(),stone,n=="job_state" ? 1 : 2);
        finish(d);
        if (n=="job_after") { CHECK(!Employment::after(d)); }
        else {
            if (n=="job_receipt") CHECK(e.receive(d));
            const auto before=e.save(inputs);
            CHECK(!e.receive(d) && e.save(inputs)==before);
        }
    } else if (n=="job_queue" || n=="job_hud" || n=="job_cash" || n=="job_reload") {
        auto e=series(7);
        CHECK(player(e).licences.count()==12);
        const auto now=e.now(),first=player(e).licences.first().value();
        auto d=run(e);
        const auto& a=player(e);
        if (n=="job_queue") { CHECK(a.licences.count()==15 && a.licences.last()==now+d.race()->first_delivery()->licence_until); }
        else if (n=="job_hud") { CHECK(remaining(a.licences,e.now()).left_ticks==first-e.now()); }
        else if (n=="job_cash") { CHECK(a.cash==opening+8*d.transaction_micro()); }
        else { auto copy=reload(e); CHECK(copy.consecutive_wins()==8 && player(copy).licences.count()==15); }
    } else if (n=="job_hire" || n=="job_limit" || n=="job_decline" || n=="job_hired_save") {
        auto e=series(3);
        CHECK(player(e).licences.count()==4);
        const auto before=player(e).cash;
        for (unsigned i=2;i<=6;++i) CHECK(e.invite(i,{variant(),7*unit}));
        if (n=="job_decline") {
            CHECK(e.hire(2,false)==HireStatus::declined && player(e).licences.count()==4 && player(e).cash==before);
        } else {
            for (unsigned i=2;i<=5;++i) {
                CHECK(e.hire(i)==HireStatus::hired && player(e).licences.count()==5-i);
                CHECK(e.hire(i)==HireStatus::busy);
            }
            if (n=="job_hire") { CHECK(e.roster().employees(1)==4 && player(e).cash==before-428*unit && e.consecutive_wins()==3); }
            else if (n=="job_limit") { CHECK(e.hire(6)==HireStatus::no_licence && !e.roster().find(6)->employer); }
            else {
                auto copy=reload(e);
                CHECK(copy.roster().employees(1)==4 && !player(copy).licences.count());
                run(copy);
                CHECK(player(copy).licences.count()==2 && copy.consecutive_wins()==4);
            }
        }
    } else if (n=="job_earliest" || n=="job_expire") {
        auto e=series(3);
        auto licences=player(e).licences;
        const auto a=licences.first().value(),z=licences.last().value();
        if (n=="job_earliest") { CHECK(licences.spend(a)==a && licences.first().value()>a && licences.count()==3); }
        else { CHECK(licences.expire(z)==2 && licences.count()==2 && licences.expire(z+1)==2 && !licences.count()); }
    } else if (n=="job_wear") {
        auto e=series(2,true);
        const auto distance=e.condition()->odometer_mm;
        auto copy=reload(e);
        run(copy);
        CHECK(copy.condition()->odometer_mm>distance && copy.consecutive_wins()==3 && copy.save(inputs)[4]==5);
    } else if (n=="job_cancel") {
        auto e=series(2);
        auto d=leg(player(e).cash,truck(),stone,2);
        d.step(DepotAction::load); d.step(DepotAction::drop);
        CHECK(!e.receive(d) && e.consecutive_wins()==2 && player(e).licences.count()==2);
    } else return false;
    return true;
}

// The same pilot, gates, HUD and company ledger as the external-data
// sessions on a small circular track with a slower truck in lane two.
CircuitGame line(const Employment& e,unsigned previous) {
    auto front=truck(),back=front;
    back.max_torque_nm*=.35f;
    CircuitGame game(circle_stand::circle());
    CircuitEntry entry{e.condition().value_or(Condition{}),e.now(),player(e).cash,previous};
    CHECK(game.line_up({front,back},1,42,19,24,entry));
    return game;
}
void laps(CircuitGame& game) {
    while (!game.ended() && game.tick()<40000) CHECK(game.step());
    CHECK(game.ended() && game.prize().settled && game.cars()[0].standing.lap.finish && game.place(0)==1);
}

bool ring(Name n) {
    if (n.substr(0,5)!="ring_") return false;
    auto e=series(2,true);
    auto game=line(e,e.consecutive_wins());
    if (n=="ring_quit") {
        CHECK(game.step(CircuitInput{DriveKey::release,Turn::centre,true}));
        CHECK(e.receive(game) && !e.consecutive_wins() && player(e).licences.count()==2);
    } else if (n=="ring_wrong") {
        auto wrong=line(e,0);
        CHECK(wrong.step(CircuitInput{DriveKey::release,Turn::centre,true}));
        CHECK(!e.receive(wrong) && e.consecutive_wins()==2);
    } else if (n=="ring_prefix" || n=="ring_restore") {
        for (unsigned j=0;j<800;++j) CHECK(game.step());
        const auto bytes=game.save();
        auto resumed=line(e,n=="ring_prefix" ? 1u : 2u);
        CHECK(resumed.resume({bytes.data(),bytes.size()})==(n=="ring_restore"));
    } else if (n=="ring_third" || n=="ring_next") {
        const auto cash=player(e).cash;
        laps(game);
        CHECK(game.prize().licences.count()==2 && e.receive(game) && e.consecutive_wins()==3);
        CHECK(player(e).licences.count()==4 && player(e).cash==cash+5000*unit && !e.receive(game));
        if (n=="ring_next") {
            auto copy=reload(e);
            auto d=run(copy);
            CHECK(copy.consecutive_wins()==4 && player(copy).licences.count()==6 && d.race()->first_delivery()->grants==2);
        }
    } else return false;
    return true;
}

void word(Bytes& b,std::size_t p,std::uint32_t x) {
    for (unsigned j=0;j<4;++j) b.at(p+j)=static_cast<std::uint8_t>(x>>(8*j));
}
void stamp(Bytes& b) {
    word(b,8,static_cast<std::uint32_t>(b.size()));
    word(b,b.size()-4,detail::checksum({b.data(),b.size()-4}));
}
bool snapshot(Name n) {
    if (n.substr(0,5)!="save_") return false;
    const bool worn=n=="save_fuel" || n=="save_damage" || n=="save_nested";
    auto d=leg(opening,truck(),stone,0);
    if (worn) {
        Condition c;
        if (n=="save_damage") c.engine_ppb=900000000;
        CHECK(d.resume_fuel(c));
    }
    finish(d);
    auto e=Employment::after(d).value();
    auto b=e.save(inputs);
    CHECK(b.size()>=132 && b[4]==8 && b[120]==1);
    auto load=[](const Bytes& bytes) { return Employment::load({bytes.data(),bytes.size()},inputs,{variant()}); };
    auto bad=[&](Bytes bytes) {
        stamp(bytes);
        CHECK(std::holds_alternative<base::Diagnostic>(load(bytes)));
    };
    if (n=="save_legacy" || n=="save_old_garage") {
        if (n=="save_old_garage") b=series(1).save(inputs);
        const auto layout=b[124];
        b.erase(b.begin()+120,b.begin()+128);
        word(b,4,layout); stamp(b);
        auto old=std::get<Employment>(load(b));
        CHECK(old.save(inputs)==b && !old.consecutive_wins() && player(old).licences.count()==1);
        CHECK(old.garage().has_value()==(n=="save_old_garage"));
    } else if (n=="save_empty") { word(b,120,0); bad(b); }
    else if (n=="save_large") { word(b,120,0x80000000u); bad(b); }
    else if (n=="save_unknown") { word(b,124,9); bad(b); }
    else if (n=="save_recursive") { word(b,124,8); bad(b); }
    else if (n=="save_repeated") { word(b,124,5); bad(b); }
    else if (n=="save_zero") { word(b,124,0); bad(b); }
    else if (n=="save_wrong_layout") { word(b,124,2); bad(b); }
    else if (n=="save_nested") { word(b,128,2); bad(b); }
    else if (n=="save_truncated") {
        for (std::size_t j=116;j<b.size();++j) bad(Bytes(b.begin(),b.begin()+static_cast<std::ptrdiff_t>(j)));
    } else if (n=="save_tail") { b.push_back(1); bad(b); }
    else if (n=="save_grants") {
        auto f=reload(series(3));
        CHECK(f.consecutive_wins()==3 && player(f).licences.count()==4);
    } else if (n=="save_fuel" || n=="save_damage") {
        auto next=reload(e);
        CHECK(!next.garage() && next.condition() && next.condition()==e.condition() && next.consecutive_wins()==1);
        CHECK(b[124]==(n=="save_damage" ? 7u : 4u));
    } else if (n=="save_career") {
        auto next=reload(e);
        run(next);
        CHECK(!next.garage() && next.consecutive_wins()==2 && player(next).licences.count()==2);
    } else return false;
    return true;
}

bool variants(Name n) {
    if (n.substr(0,5)!="grid_") return false;
    auto v=truck();
    std::vector<VehicleSpec> fleet{v,v,v};
    fleet[1].slot=1; fleet[2].slot=2;
    std::vector<Variant> catalog;
    for (unsigned i=0;i<5;++i) {
        auto opt=variant(i<2 ? 0u : 1u);
        opt.id=i;
        catalog.push_back(opt);
    }
    auto select=[&](unsigned seed=42) { return select_drivers(fleet,catalog,0,0,stone,{1000,2500},seed); };
    if (n=="grid_same") {
        auto g=select();
        CHECK(g.size()==4 && std::count_if(g.begin(),g.end(),[](auto& x){ return x.vehicle.slot==1; })==3);
    } else if (n=="grid_variant") {
        std::set<unsigned> ids;
        for (auto& r:select()) CHECK(ids.insert(*r.variant).second);
        CHECK(ids.size()==4 && !ids.count(0) && ids.count(1));
    } else if (n=="grid_unknown") {
        auto g=select_drivers(fleet,catalog,0,{},stone,{1000,2500},42);
        CHECK(g.size()==3 && std::all_of(g.begin(),g.end(),[](auto& x){return x.vehicle.slot==1;}));
    } else if (n=="grid_seed") {
        CHECK(select()[0].variant==select()[0].variant && select()[0].variant!=select(43)[0].variant);
    } else if (n=="grid_role") {
        catalog[3].trucker=false; catalog[4].kind=VehicleKind::tractor;
        CHECK(select().size()==2);
    } else if (n=="grid_invalid") {
        catalog[1].id=4; catalog[2].slot=8;
        CHECK(select().size()==2);
    } else if (n=="grid_body") {
        fleet[1].body=Body::car;
        CHECK(select().size()==1);
    } else if (n=="grid_power") {
        fleet[1].max_torque_nm=0;
        CHECK(select().size()==1);
    } else if (n=="grid_tank") {
        CHECK(select_drivers(fleet,catalog,0,0,fuel,{1000,2500},42).empty());
    } else if (n=="grid_limit") {
        for (unsigned j=5;j<30;++j) {
            auto opt=variant(1); opt.id=j; catalog.push_back(opt);
        }
        CHECK(select().size()==Dispatch::capacity);
    } else if (n=="grid_duplicate" || n=="grid_start" || n=="grid_radio" || n=="grid_distinct" || n=="grid_money") {
        auto g=select();
        auto d=service_stand::trip();
        if (n=="grid_duplicate") {
            g.back().variant=g[0].variant;
            CHECK(!d.enable_race({},g));
        } else {
            CHECK(d.enable_race({},g));
            d.step(DepotAction::load);
            const auto& cars=d.race()->drivers();
            if (n=="grid_start") { CHECK(d.place()==5 && d.race()->field()==5); }
            else if (n=="grid_radio") {
                Radio::Peers peers;
                radio_peers(peers,&d,nullptr,0);
                CHECK(peers.size()>=4);
                for (unsigned j=0;j<4;++j)
                    CHECK(peers[j].id==j+2 && peers[j].revision==*g[j].variant);
            } else {
                for (unsigned i=0;i<7000 && !d.race()->complete();++i) d.step(DepotAction::none,DriveKey::release);
                CHECK(d.race()->complete());
                std::set<unsigned> ids;
                for (unsigned i=0;i<4;++i) {
                    const auto& r=cars[i];
                    CHECK(r.finish && r.variant==g[i].variant && ids.insert(*r.variant).second);
                    if (n=="grid_money") {
                        const bool won=d.race()->first_delivery()->driver==i+1;
                        CHECK(r.transaction_micro==std::llround(r.lot.rate*(won ? 1.5e6 : 1.e6)));
                    }
                }
            }
        }
    } else return false;
    return true;
}

bool check(Name n) {
    return award(n) || career(n) || snapshot(n) || ring(n) || variants(n);
}

int fleet(const char* root,const char* path,const char* ev) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto rigs=std::get<std::vector<WheelRig>>(assets::wheel_rigs(dir,c));
    auto data=adapters::read_file(std::filesystem::u8path(path),formats::goods_limit);
    auto goods=std::get<std::vector<Product>>(assets::load_goods(path,{data.data(),data.size()}));
    auto bytes=adapters::read_file(std::filesystem::u8path(ev),formats::variants_limit);
    auto catalog=std::get<assets::Variants>(assets::load_variants(ev,{bytes.data(),bytes.size()},c));
    const auto item=std::find_if(goods.begin(),goods.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(item!=goods.end() && goods.at(35).fuel);
    auto& vehicles=c.vehicles;
    const auto& lead=vehicles.at(21);
    auto contract=offer(lead,*item,1000);
    CHECK(contract && catalog.at(63).slot==lead.slot);
    std::cout<<"g";
    for (unsigned i=0;i<=12;++i) std::cout<<' '<<victory_grants(i);
    std::cout<<'\n';
    // Match recorded EVehicles identities. The starting points here are a
    // short controlled approach, not the original long-distance geometry.
    for (unsigned j=0;j<2;++j) {
        std::vector<Entrant> grid;
        for (unsigned k=0;k<5;++k) {
            unsigned id=0;
            CHECK(std::cin>>id);
            const auto& opt=catalog.at(id);
            CHECK(opt.trucker && opt.kind==VehicleKind::lorry);
            Entrant e{vehicles.at(opt.slot)};
            e.variant=opt.id;
            grid.push_back(e);
        }
        auto d=leg(opening,lead,*item,0,Mode::solo,nullptr,nullptr,&grid);
        d.step(DepotAction::load);
        for (unsigned t=0;t<12000 && !d.race()->complete();++t) d.step(DepotAction::none,DriveKey::release);
        CHECK(d.race()->complete() && d.race()->first_delivery() && d.race()->winner_licences().count()==1);
        for (unsigned k=0;k<5;++k) {
            const auto& car=d.race()->drivers()[k];
            CHECK(car.variant && car.finish && car.transaction_micro>0);
            std::cout<<"d "<<j<<' '<<*car.variant<<' '<<car.vehicle.slot<<' '<<car.finish<<' '
                     <<std::llround(car.lot.rate*1e6)<<' '<<car.transaction_micro<<'\n';
        }
    }
    // Same physical tractor and goods as the player. A tanker is exempt,
    // a dry trailer competes with lorries on the same contract.
    constexpr FreightDistances dist{1000,2500};
    for (unsigned i=26;i<=38;++i) for (unsigned j=39;j<=42;++j) {
        auto t=Train::make(vehicles.at(i),vehicles.at(j),rigs.at(i),rigs.at(j));
        CHECK(t);
        if (hitch_check(t->link(),{},t->aligned({}))!=HitchResult::ready) continue;
        const auto v=t->combined();
        const auto& product=j==41 ? goods.at(35) : *item;
        const auto quote=warehouse_quote(v,product,dist);
        CHECK(quote);
        auto grid=select_drivers(vehicles,catalog,i,{},product,dist,100*i+j);
        CHECK(grid.size()==(j==41 ? 0u : Dispatch::capacity));
        std::cout<<"p "<<i<<' '<<j<<' '<<std::llround(quote->seconds*1000)<<' '<<std::llround(quote->lot.rate*1e6);
        for (const auto& r:grid) {
            auto lot=competitor(r.vehicle,product,quote->lot);
            CHECK(lot && lot->rate>0 && r.variant);
            std::cout<<' '<<*r.variant<<' '<<r.vehicle.slot<<' '<<std::llround(lot->quantity*1e6)<<' '<<std::llround(lot->rate*1e6);
        }
        std::cout<<'\n';
    }
    for (unsigned s=1;s<=128;++s) {
        auto pool=select_drivers(vehicles,catalog,21,63,*item,dist,s);
        CHECK(pool.size()==5);
        std::cout<<"a "<<s;
        for (auto& opt:pool) std::cout<<' '<<*opt.variant<<' '<<opt.vehicle.slot;
        std::cout<<'\n';
    }
    // Carry a paid career between short legs, reloading the same format as
    // --company-load after each step. No state is injected at the finish.
    auto e=Employment::start(catalog.at(63),opening).value();
    for (unsigned i=1;i<=11;++i) {
        const auto mode=i==9 ? Mode::second : i==11 ? Mode::solo : Mode::shared;
        auto d=leg(player(e).cash,lead,*item,e.consecutive_wins(),mode,nullptr,&vehicles.at(19));
        finish(d);
        const auto& a=*d.race()->first_delivery();
        const auto hud=dashboard(d,&e);
        CHECK(e.receive(d) && !e.receive(d));
        const auto b=e.save(inputs);
        CHECK(!b.empty());
        auto copy=std::get<Employment>(Employment::load({b.data(),b.size()},inputs,catalog));
        CHECK(copy.save(inputs)==b && copy.consecutive_wins()==e.consecutive_wins());
        e=std::move(copy);
        std::cout<<"w "<<i<<' '<<e.consecutive_wins()<<' '<<a.driver<<' '<<a.grants<<' '
                 <<player(e).licences.count()<<' '<<hud.licences.count<<' '<<e.now()<<' '
                 <<a.licence_until<<' '<<a.tick<<' '<<d.transaction_micro()<<' '<<player(e).cash
                 <<' '<<static_cast<unsigned>(b[4])<<' '<<b.size()<<' '<<detail::checksum({b.data(),b.size()-4})<<'\n';
    }
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==5 && Name{argv[1]}=="--fleet") return fleet(argv[2],argv[3],argv[4]);
    return atomic_main(argc,argv,check);
}
