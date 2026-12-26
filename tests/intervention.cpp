#include "encounter_stand.hpp"
#include "patrol_world.hpp"
#include <reht2/session/hud.hpp>

namespace {
using namespace encounter_stand;
namespace pw=patrol_world;
using K=RadioKey;
using R=Reception;
using T=Intervention::Threat;
using I=Intervention;

Product product_for(bool hidden) {
    auto p=item;
    p.unit_value=50000;
    if (hidden) {
        p.key="SECRET"; p.id=1; p.declared=item.key; p.illegal=true;
        p.illicit_factor=1.3;
    }
    return p;
}

bool invoice(Name n) {
    TrafficLaw l;
    constexpr auto fine=19500*money,car=24000*money;
    const auto& p=l.pending();
    if (n=="ordinary") return !illicit_cost(product_for(false));
    if (n=="concealed") return illicit_cost(product_for(true))==fine;
    if (n=="blank") { auto g=product_for(true); g.declared.clear(); return !illicit_cost(g); }
    if (n=="bad_factor") { auto g=product_for(true); g.illicit_factor=NAN; return !illicit_cost(g); }
    if (n=="clean") return !l.inspect(0,0,500000,0) && !p.amount();
    if (n=="boundary") return !l.inspect(fine,30000,199999,500000);
    if (n=="cargo") return l.inspect(fine,30000,200000,500000) && p.amount()==fine && p.message()==9;
    if (n=="wanted") return l.inspect(fine,30000,199999,499999) && p.amount()==car && p.message()==13;
    if (n=="roll") return !l.inspect(fine,30000,1000000,0) && !l.inspect(fine,1,1,1000000);
    if (n=="invalid") return !l.inspect(-1,30000,0,0) && !l.inspect(high,30000,0,0);
    if (n=="both") return l.inspect(fine,30000,200000,499999) && p.amount()==fine+car && p.message()==15;
    if (n=="later") return l.inspect(fine,0,900000,0) && l.inspect(fine,30000,900000,0) && p.amount()==fine+car;
    if (n=="same") return l.inspect(fine,30000,900000,0) && !l.inspect(fine,30000,900000,0);
    if (n=="sum") return l.inspect(fine*2,30000,900000,0) && l.collect() && !l.collect() && l.spent()==2*fine+car;
    if (n=="radar") return !l.speeding(25,90) && !l.speeding(25,0) && !l.speeding(NAN,90);
    if (n=="low") return l.speeding(26,90) && p.message()==10 && p.speed==250*money;
    if (n=="middle") return l.speeding(30,90) && p.speed==500*money;
    if (n=="fast") return l.speeding(36,90) && p.speed==750*money;
    if (n=="bribe") return l.refusal(1) && p.message()==11 && p.amount()==200*money;
    if (n=="bits") {
        for (unsigned i=1;i<=7;++i) {
            CHECK(l.refusal(i));
            CHECK(p.bribery==money*((i&1)*200+(i&2)*250+(i&4)*75));
            l.forgive();
        }
        return !l.refusal(0) && !l.refusal(8);
    }
    if (n=="expiry") return l.crash(1,Fault::reverse,1,true,true) && l.refusal(7) &&
        l.expire(2+180*hz) && p.amount()==1000*money && p.message()==11;
    if (n=="forgive") return l.refusal(4) && l.collect() && l.inspect(fine,0,500000,0) &&
        (l.forgive(),!p.amount() && l.spent()==300*money && l.receipt().message()==11);
    return false;
}

bool price(Name n) {
    if (n=="waive") return street_price(K::waive,830*money,0,0)==700*money;
    if (n=="clear") return !street_price(K::waive,0,1000,0);
    if (n=="escort") return street_price(K::escort,0,912,0)==500*money;
    if (n=="detain") return street_price(K::detain,0,0,1099)==600*money;
    if (n=="truce") return street_price(K::truce,0,1000,0)==700*money;
    if (n=="attack") return street_price(K::attack,0,0,251)==180*money;
    if (n=="small") return street_price(K::escort,0,519.9,0)==19*money;
    if (n=="ten") return street_price(K::escort,0,521,0)==30*money;
    if (n=="exact") return street_price(K::escort,0,700,0)==200*money;
    if (n=="hundred") return street_price(K::escort,0,701,0)==300*money;
    if (n=="cheap") return !street_price(K::escort,0,500,0) && !street_price(K::detain,0,500,499);
    if (n=="invalid") return !street_price(K::truce,0,NAN,0) && !street_price(K::truce,0,0,INFINITY);
    if (n=="unknown") return !street_price(K::help,0,4000,4000);
    if (n=="negative") return !street_price(K::waive,-1,1000,1);
    return false;
}

bool service(Name n) {
    I s;
    TrafficLaw law;
    StreetOffer o{{129,Channel::police,18,40.},K::escort,700*money};
    auto go=[&](bool willing=true,unsigned roll=0){return s.resolve(law,o,5,willing,roll);};
    if (n=="channel") { o.station.channel=Channel::driver; return go()==R::unavailable; }
    if (n=="id") { o.station.id=0; return go()==R::unavailable; }
    if (n=="cost") { o.price_micro=0; return go()==R::unavailable; }
    if (n=="invalid") return go(true,1000000)==R::unavailable;
    if (n=="target") { o.rival=1; return go()==R::unavailable; }
    if (n=="no_debt") { o.request=K::waive; return go()==R::unavailable; }
    if (n=="refuse") return go(false)==R::refused && law.pending().bribery==500*money && !s.covered(5);
    if (n=="guard") return go()==R::ok && s.guard==18 && s.covered(4+I::term) && !s.covered(5+I::term);
    if (n=="repeat") return go()==R::ok && go()==R::unavailable && s.accepted==1;
    if (n=="refresh") return go()==R::ok && s.resolve(law,o,5+I::term,true,0)==R::ok && s.accepted==2;
    if (n=="waive" || n=="deny") {
        CHECK(law.inspect(300*money,0,200000,0));
        o.request=K::waive;
        if (n=="deny") return go(false)==R::refused && law.pending().amount()==500*money && !s.exempt;
        return go()==R::ok && !law.pending().amount() && !law.spent() && s.exempt;
    }
    o.request=K::detain;
    if (n=="missing") return go()==R::unavailable;
    o.rival=4;
    if (n=="detain") return go()==R::ok && s.delayed(5,4) && !s.delayed(5,3) && !s.delayed(5,0);
    if (n=="release") return go()==R::ok && s.delayed(4+I::hold,4) && !s.delayed(5+I::hold,4);
    if (n=="honest") return go(false)==R::refused && law.pending().bribery==300*money && !s.delayed(5,4);
    o.station.channel=Channel::mafia;
    o.request=K::attack;
    if (n=="attack") return go(false,699999)==R::ok && s.delayed(5,4) && !s.cheated;
    if (n=="lie") return go(true,700000)==R::refused && !s.delayed(5,4) && s.cheated==1 && !law.pending().amount();
    o.request=K::truce;
    o.rival=0;
    s.follow(4,18,4,0,3000);
    if (n=="pact") return go()==R::ok && s.covered(5) && !s.challenger && s.escaped==1;
    if (n=="cheat") return go(true,999999)==R::refused && s.challenger==18 && !s.covered(5);
    if (n=="lock") return go()==R::ok && !s.eligible(K::truce,6) && s.eligible(K::truce,5+I::term);
    if (n=="revision") { auto newer=o; ++newer.station.revision; return !newer.same(o); }
    if (n=="distance") { auto nearer=o; --nearer.station.metres; return nearer.same(o); }
    return false;
}

bool threat(Name n) {
    I s;
    const auto value=n=="cash" ? 210. : 1000.;
    const auto tick=1+I::grace;
    if (n=="far") return !s.follow(1,4,100.001,0,1000) && !s.demands;
    if (n=="empty") return !s.follow(1,4,1,0,0) && !s.challenger;
    if (n=="no_car") return !s.follow(1,0,1,0,100) && !s.challenger;
    if (n=="cover") return !s.follow(1,4,1,0,100,true) && !s.demands;
    if (n=="invalid") return !s.follow(1,4,NAN,0,100) && !s.follow(1,4,0,NAN,100) && !s.demands;
    CHECK(!s.follow(1,4,100.,0,value));
    if (n=="entry") return s.demand==700*money && s.challenger==4 && s.demands==1 && s.threat==T::demand;
    if (n=="grace") return !s.follow(tick-1,4,4,0,value) && s.threat==T::demand;
    if (n=="fast") return !s.follow(tick,4,4,1,value) && s.threat==T::pursuing;
    if (n=="reverse") return !s.follow(tick,4,4,-3,value) && s.threat==T::pursuing;
    if (n=="pursue") return !s.follow(tick,4,12.001,0,value) && s.threat==T::pursuing;
    if (n=="edge") return !s.follow(tick,4,200.,0,value) && s.challenger==4;
    if (n=="escape") return !s.follow(tick,4,200.001,0,value) && s.threat==T::escaped && s.escaped==1;
    if (n=="police") return !s.follow(tick,4,3,0,value,true) && !s.challenger && s.escaped==1;
    if (n=="gone") return !s.follow(tick,0,5,0,value) && s.threat==T::escaped;
    if (n=="new") return !s.follow(tick,5,5,0,value) && s.challenger==5 && s.demands==2 && !s.robberies;
    if (n=="cash") return !s.follow(tick,4,1,0,150.) && s.taken==150*money && s.robberies==1 && !s.confiscated;
    CHECK(s.follow(tick,4,12.,.99,value));
    if (n=="surrender") return s.threat==T::robbed && s.confiscated && s.robberies==1 && !s.taken;
    if (n=="repeat") return !s.follow(tick+1,4,1,0,1000.) && !s.follow(tick+2,5,1,0,1000.) && s.robberies==1;
    return false;
}

bool manifest_case(Name n) {
    auto h=product_for(true);
    h.declared.clear();
    h.unit_kg=10.; h.unit_m3=.001;
    auto box=item;
    box.unit_kg=.1; box.unit_m3=1.;
    Supply supply;
    for (auto& town:supply) town={0};
    const auto v=service_stand::truck();
    DepotMap map;
    for (auto& town:map.metres) for (auto& row:town) row.fill(1000);
    const auto add=[&](unsigned code,double at){
        map.sites.push_back({17,code,{{at,0,0},1,0,3,3,2,code},0,true});
    };
    add(1,0); add(101,12);
    for (unsigned i=0;i<freight_towns;++i) add(100*i,100.+10*i);
    for (unsigned seed=0;seed<256;++seed) {
        auto board=DepotBoard::create({box,h},supply,seed,510000);
        CHECK(board);
        const auto* a=board->lookup(1,v.body);
        const auto* b=board->lookup(101,v.body);
        CHECK(a && b);
        if (!a->goods.disguised() || b->goods.disguised()) continue;
        CHECK(board->take(map,v,1,a->ticket).result==DepotResult::loaded);
        auto m=Manifest::start(*board,map,v,{});
        CHECK(m && m->advance(10) && m->pickup({12,0,0})==DepotResult::loaded);
        const auto weight=m->kilograms();
        if (n=="all") return m->surrender()==2 && !m->surrender() && !m->kilograms() && !m->posted();
        CHECK(m->confiscate()==1 && m->cargo().size()==1);
        if (n=="partial") return !m->cargo()[0].post.goods.disguised() && m->kilograms()>0 && m->kilograms()<weight;
        if (n=="receipt") return m->receipts().size()==1 && m->receipts()[0].outcome==Outcome::seized &&
            m->receipts()[0].tick==10 && !m->posted() && !m->received();
        if (n=="again") return !m->confiscate() && m->receipts().size()==1;
        if (n=="cancel") { m->cancel(); return m->posted()<0 && m->receipts().size()==2; }
        if (n=="robbed") return m->surrender()==1 && m->receipts()[1].outcome==Outcome::robbed && !m->posted();
        return false;
    }
    return false;
}

Variant bandit() {
    auto v=pw::variant(false);
    v.id=10; v.traffic=false; v.mafia=true;
    return v;
}

Delivery start(const VehicleSpec& spec,const Product& p,unsigned seed,Money cash,bool rival) {
    Order o;
    o.from="0101"; o.to="0200"; o.seed=seed;
    o.bill=Waybill{p.label(),spec.slot,0,1000000000,static_cast<std::uint64_t>(cash),0,0,p};
    auto d=std::get<Delivery>(Delivery::create(o,pw::road(),spec));
    std::vector<Entrant> grid;
    if (rival) grid={{spec,1,Location{100,0,0}},{spec,1,Location{150,0,0}}};
    CHECK(d.enable_race({},grid));
    return d;
}

bool talk(Delivery& d,Channel to) {
    if (d.press_radio(K::toggle)!=R::ok) return false;
    for (unsigned i=0;i<Radio::channels;++i) {
        if (d.radio().selected() && d.radio().selected()->channel==to) return d.press_radio(K::call)==R::ok;
        if (d.press_radio(K::next)!=R::ok) return false;
    }
    return false;
}

bool trip(Name n) {
    const bool target=n=="hud_held" || n=="far_target" || n=="detain" || n=="cycle" || n=="attack" || n=="retarget" || n=="delay";
    const bool hidden=n=="clear" || n=="refuse" || n=="seize" || n=="mixed" || n=="far" ||
                      n=="broken" || n=="pass" || n=="check" || n=="once" || n=="poor" || n=="quote";
    const bool gang=n=="hud_guard" || n=="hud_demand" || n=="hud_truce" || n=="hud_end" || n=="expiry" || n=="pact" || n=="attack" || n=="cheat" || n=="guard" || n=="robbed" ||
                    n=="repeat" || n=="auto" || n=="invalid" || n=="channel" || n=="blocked";
    const bool stolen=n=="exact" || n=="wanted" || n=="mixed" || n=="register";
    const bool close_stop=n=="seize" || n=="mixed" || n=="wanted";
    const auto spec=service_stand::truck();
    const auto seed=n=="pass" ? 1u : n=="cheat" ? 1234u : 1024u;
    auto d=start(spec,product_for(hidden),seed,n=="poor" ? 10*money : n=="exact" ? 23800*money : capital,target);
    const std::vector<Variant> fleet{pw::variant(false),pw::variant(),bandit()};
    CHECK(d.enable_traffic({pw::car()},fleet,1,pw::network()));
    Variant v;
    v.price=30000; v.slot=spec.slot;
    CHECK(!d.wanted_car(v));
    const auto at=close_stop ? 24. : n=="far" ? 60. : 45.;
    const bool guard=n=="guard" || n=="hud_guard";
    if (!gang || guard) CHECK(d.enable_patrols({pw::car()},fleet,{{0,0,at,0.,120,n=="broken" ? .2 : 1.,
                                                                           n!="refuse" && n!="deny"}}));
    if (stolen) CHECK(d.wanted_car(v));
    if (n=="register") return !d.wanted_car(v);
    if (n=="wrong_slot") { ++v.slot; return !d.wanted_car(v); }
    if (gang) {
        const auto spot=PatrolStart{0,0,n=="robbed" ? 9. : n=="expiry" ? 98. : 20.};
        if (n=="invalid") return !d.enable_gang({pw::car()},{pw::variant()},spot);
        if (n=="auto") return d.enable_gang({pw::car()},fleet);
        CHECK(d.enable_gang({pw::car()},fleet,spot) && !d.enable_gang({pw::car()},fleet,spot));
    }
    d.step(DepotAction::load);
    d.step(DepotAction::none);
    const auto& road=*d.race()->stream();
    const auto& s=road.street();
    const auto& l=road.law();
    if (n=="seize" || n=="mixed") return d.finished() && !d.state().cargo && !d.success() &&
        d.balance_micro()==capital-(n=="seize" ? 19500 : 43500)*money && l.payments()==1 &&
        l.receipt().message()==(n=="seize" ? 9u : 15u);
    if (n=="wanted") return !road.wanted() && d.state().cargo && l.spent()==24000*money && d.balance_micro()==capital-l.spent();
    if (n=="far" || n=="broken" || n=="legal") return !s.checks && !l.pending().amount();
    if (n=="pass") return s.checks==1 && !l.pending().amount();
    if (n=="check") return s.checks==1 && l.pending().illicit==19500*money && road.patrols().calls==1;
    if (n=="once") {
        for (unsigned i=0;i<5;++i) d.step(DepotAction::none);
        return s.checks==1 && l.pending().amount()==19500*money;
    }
    if (n=="robbed") {
        for (unsigned i=0;i<I::grace+2 && !d.finished();++i) d.step(DepotAction::none);
        return s.robberies==1 && d.finished() && !d.state().cargo && d.balance_micro()==capital;
    }
    if (n=="hud_demand") return dashboard(d).demand_micro==s.demand && s.demand>0;
    CHECK(talk(d,gang && !guard ? Channel::mafia : Channel::police));
    if (n=="channel") return d.press_radio(K::escort)==R::unavailable && !d.street_offer();
    if (n=="no_debt") return d.press_radio(K::waive)==R::unavailable;
    if (n=="no_rival") return d.press_radio(K::target)==R::unavailable && d.press_radio(K::detain)==R::unavailable;
    if (n=="blocked") return d.press_radio(K::attack)==R::unavailable;
    if (target) CHECK(d.press_radio(K::target)==R::ok && d.radio_target()==1);
    if (n=="cycle") return d.press_radio(K::target)==R::ok && d.radio_target()==2 &&
                           d.press_radio(K::target)==R::ok && d.radio_target()==1;
    const auto key=(hidden || stolen) ? K::waive : target ? (gang ? K::attack : K::detain) :
                   gang && !guard ? K::truce : K::escort;
    CHECK(d.press_radio(key)==R::ok && d.street_offer());
    const auto price=d.street_offer()->price_micro;
    if (n=="expiry") {
        d.step(DepotAction::drop);
        return !d.street_offer() && d.press_radio(K::confirm)==R::unavailable && !d.radio_spent_micro();
    }
    if (n=="far_target") {
        CHECK(d.press_radio(K::target)==R::ok && d.radio_target()==2 && d.press_radio(key)==R::ok);
        return d.street_offer()->rival==2;
    }
    if (n=="haggling") return d.press_radio(K::waive)==R::unavailable && d.street_offer()->request==K::escort;
    if (n=="quote") return price==19300*money && !d.radio_spent_micro() && d.balance_micro()==capital;
    if (n=="retarget") return d.press_radio(K::target)==R::ok && !d.street_offer() && d.press_radio(K::confirm)==R::unavailable;
    if (n=="abort") return d.press_radio(K::back)==R::ok && !d.street_offer() && !d.radio_spent_micro();
    if (n=="off") return d.press_radio(K::toggle)==R::ok && !d.street_offer() && !d.radio_spent_micro();
    if (n=="end") { d.step(DepotAction::drop); return !d.street_offer() && !d.radio_spent_micro(); }
    if (n=="again") return d.press_radio(key)==R::unavailable && d.street_offer()->price_micro==price;
    const auto answer=d.press_radio(K::confirm);
    CHECK(!d.street_offer());
    if (n=="poor") return answer==R::funds && !d.radio_spent_micro() && l.pending().amount()==19500*money;
    if (n=="refuse" || n=="deny") return answer==R::refused && s.refused==1 && !d.radio_spent_micro() &&
        l.pending().amount()==(n=="refuse" ? 19700 : 500)*money && road.patrols().warning;
    if (n=="exact") return answer==R::ok && !d.balance_micro() && d.radio_spent_micro()==23800*money;
    CHECK(d.radio_spent_micro()==price && d.balance_micro()==capital-price);
    if (n=="cheat") return answer==R::refused && s.cheated==1 && s.challenger && !s.covered(2);
    CHECK(answer==R::ok && s.accepted==1);
    if (n=="hud_truce") return dashboard(d).truce_until==2+I::term && !dashboard(d).demand_micro;
    if (n=="hud_guard") return dashboard(d).escort_until==2+I::term && !dashboard(d).demand_micro;
    if (n=="hud_held") return dashboard(d).held_driver==1 && dashboard(d).held_until==2+I::hold;
    if (n=="hud_end") { d.step(DepotAction::drop); return !dashboard(d).truce_until; }
    if (n=="clear") return !l.pending().amount() && !road.patrols().warning && d.state().cargo && s.exempt;
    if (n=="guard") return s.guard && s.escaped==1 && !s.challenger && s.covered(2);
    if (n=="pact") return s.truce_until==2+I::term && s.escaped==1 && !s.challenger;
    if (n=="repeat") return d.press_radio(K::confirm)==R::unavailable && d.press_radio(key)==R::unavailable &&
                            d.radio_spent_micro()==price;
    if (n=="detain" || n=="attack") return s.delayed(3,1) && !s.delayed(3,2);
    if (n=="delay") {
        for (unsigned i=0;i<120;++i) d.step(DepotAction::none);
        const auto& drivers=d.race()->drivers();
        return drivers[0].station_m()-100.<drivers[1].station_m()-150. && s.delayed(122,1);
    }
    return false;
}

bool pursuit(Name n) {
    // Jump over uneventful spans. Keep the physics tick local to each observation.
    pw::World w;
    CHECK(w.add({{0,0,55.,0.,90}}));
    w.player.cab={10.,0.,0.,0.};
    w.player.speed=30.;
    w.run(1);
    const auto& law=w.flow.law();
    const auto& log=w.flow.patrols();
    if (n=="post") return log.detected==1 && law.pending().speed==500*money;
    CHECK(log.calls==1 && log.warning==2 && !law.spent());
    if (n=="call") return w.cars[0].priority();
    w.tick+=30*hz;
    w.run(1);
    if (n=="repeat") return log.repeats==1 && log.warning==3;
    w.tick+=20*hz;
    w.run(1);
    if (n=="ignore") return log.ignored==1 && log.warning==4;
    w.player.cab.x=300.;
    w.run(1);
    if (n=="away") return !w.cars[0].priority() && law.pending().speed==500*money;
    w.player.cab.x=30.;
    w.player.speed=0.;
    w.run(1);
    if (n=="return") return log.complied==1 && !log.warning && law.spent()==500*money;
    w.run(3);
    return n=="once" && law.payments()==1 && log.detected==1 && !law.pending().amount();
}

bool test(Name key) {
    const auto sep=key.find('.');
    if (sep==key.npos) return false;
    const auto group=key.substr(0,sep),n=key.substr(sep+1);
    if (group=="invoice") return invoice(n);
    if (group=="price") return price(n);
    if (group=="service") return service(n);
    if (group=="threat") return threat(n);
    if (group=="manifest") return manifest_case(n);
    if (group=="pursuit") return pursuit(n);
    if (group=="trip") return trip(n);
    return false;
}

int survey(const char* root,const char* goods_file,const char* vehicles) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods_file),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods_file,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    for (const auto& hidden:products) if (hidden.illegal) {
        const auto legal=std::find_if(products.begin(),products.end(),[&](const auto& p){
            return !p.illegal && !p.fuel && p.body==hidden.body;
        });
        CHECK(legal!=products.end());
        auto load=disguise(*legal,{hidden},250001,2,0);
        CHECK(load.disguised() && load.key==hidden.key);
        TrafficLaw law;
        CHECK(law.inspect(illicit_cost(load),0,200000,0) && law.collect());
        std::cout << hidden.id << ' ' << law.spent() << ' ';
    }
    const auto real=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(real!=products.end());
    const auto& v=f.at(64);
    const auto& spec=c.vehicles.at(v.slot);
    auto d=start(spec,*real,1024,capital,false);
    CHECK(d.enable_traffic(c.vehicles,f,1,pw::network()) && d.enable_patrols(c.vehicles,f,{{0,0,25.,0.,120}}));
    CHECK(d.wanted_car(v) && d.enable_gang(c.vehicles,f,PatrolStart{0,0,65.,0.}));
    d.step(DepotAction::load);
    d.step(DepotAction::none);
    const auto& road=*d.race()->stream();
    CHECK(road.law().payments()==1 && road.street().demands==1 && talk(d,Channel::mafia));
    CHECK(d.press_radio(K::truce)==R::ok && d.press_radio(K::confirm)==R::ok);
    std::cout << v.price << ' ' << d.police_spent_micro() << ' ' << std::llround(d.gross()*1.e6) << ' '
              << d.radio_spent_micro() << ' ' << d.balance_micro() << ' ' << road.street().escaped << ' '
              << road.street().truce_until << '\n';
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==5 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4]);
    return atomic_main(argc,argv,test);
}
