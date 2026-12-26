#include "firm_stand.hpp"
#include "patrol_world.hpp"

#include <reht2/assets/dealers.hpp>
#include <reht2/assets/station.hpp>
#include <reht2/session/hud.hpp>

namespace {
using namespace firm_stand;
namespace pw=patrol_world;
using Kind=SiteKind;
using D=DealStatus;
using R=Reception;
const DealerCatalog all{{},{{1,2,3},{4,5},{6,7}}};
const Location centre{},old{0,80,0},gang{1000,0,0},delivery{600,0,0};
const ParkingSites bays{{22,Kind::market,1,centre,true},{23,Kind::market,1,{50,0,0},true},
    {24,Kind::market,1,{80,0,0},true},{25,Kind::used,2,old,true},{26,Kind::hidden,3,gang,true},
    {50,Kind::market,2,{500,0,0},false},{52,Kind::market,5,delivery,false},
    {49,Kind::market,3,{-650,0,0},false}};

Fleet cars() {
    auto f=fleet(8);
    for (auto& v:f) {
        v.ai_cost_factor=3;
        v.price=10000+v.id*1000;
        v.color=v.id;
    }
    return f;
}
const auto models=cars();
SalesDesk agent(const Stand& s) {
    return {0x80000000u|s.site.node,s.variant,s.site.position,Title::at(s.site.kind).stolen};
}
Employment game(Money cash=capital,bool fail=false) {
    for (unsigned i=0;i<64;++i) {
        auto g=Employment::start(models[0],cash).value();
        CHECK(g.populate(bays,models,i,{3,1,1,0}));
        auto m=*g.market();
        if (failed_order(m.order_draw())==fail) return g;
    }
    throw std::logic_error("seed");
}
SalesDesk desk(const Employment& g,Location at=centre) {
    return agent(*g.market()->nearest(at,g.now()));
}
D request(Employment& g,unsigned id=2,bool mafia=false) {
    return g.order_vehicle(desk(g,mafia ? gang : centre),id,all,models);
}
Employment reload(const Employment& g,const ParkingSites& area=bays) {
    const auto bytes=g.save({});
    CHECK(!bytes.empty());
    auto copy=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},models,area));
    CHECK(copy.save({})==bytes);
    return copy;
}

bool value(Name n) {
    auto v=models[0];
    Condition c;
    ShopTable table;
    for (unsigned i=0;i<19;++i) table.prices[i]=10+i;
    auto quote=[&](unsigned flags=0){return appraise(v,Title::from(flags),&c,&table);};
    if (n=="new") return quote().total()==10000*money;
    if (n=="used") return quote(1).total()==6500*money;
    if (n=="stolen") return quote(2).total()==4500*money;
    if (n=="both") return quote(3).total()==2925*money;
    if (n=="odd") { v.price=101; return quote(3).total()==29542500; }
    if (n=="zero") { v.price=0; return !quote().complete; }
    if (n=="police") { v.police=true; return !quote().complete; }
    if (n=="wrong") { c.slot=1; return !quote().complete; }
    if (n=="bad") { c.fuel_ppb=Condition::full+1; return !quote().complete; }
    if (n=="invalid") return !Equipment::from_buttons(tyre_pair);
    if (n=="empty") return appraise(v,{},&c).complete;
    if (n=="wear") { c.damage_ppb[1]=100000000; return quote().damage==500*money; }
    if (n=="tyres") { c.tyres_ppb=750000000; return quote().damage==1250*money; }
    if (n=="brakes") { c.brakes_ppb=0; return quote(1).total()==1500*money; }
    if (n=="engine") {
        c.damage_ppb[0]=100000000; c.engine_ppb=800000000;
        return quote().damage==1000*money;
    }
    if (n=="round") { c.tyres_ppb-=1; return quote().damage==5; }
    c.equipment=Equipment::from_buttons(1u<<3).value();
    if (n=="no_price") return !appraise(v,{},&c).complete;
    if (n=="kit_damage") { c.brakes_ppb=0; return quote(3).total()==-2062*money; }
    if (n=="dual") { table.prices[3]=0; return !quote().complete; }
    c.equipment=Equipment::from_buttons(option_mask^offroad).value();
    if (n=="full_kit") return quote(2).parts==341*money;
    c.equipment=Equipment::from_buttons(option_mask^highway).value();
    return n=="change" && quote(2).parts==342*money;
}

bool stock(Name n) {
    if (n=="low") return broker_fee({-1720,3950,3})==6600*money;
    if (n=="high") return broker_fee({-3000,-4715,20})==6600*money;
    if (n=="below") return failed_order(699999);
    if (n=="boundary") return !failed_order(700000);
    if (n=="after") return !failed_order(999999);
    if (n=="near") return broker_fee({-1717,3954,3})==6603300000;
    if (n=="other") return broker_fee({-3000,-4715,30})==6606600000;
    if (n=="far") return !broker_fee({0,0,std::numeric_limits<double>::infinity()});
    if (n=="bands") return std::abs(assortment_weight(11,50000)-.001)<1.e-14 &&
        std::abs(assortment_weight(11,40000)-assortment_weight(11,60000))<1.e-14;
    auto area=bays;
    if (n=="tie" || n=="permute") area.back().position[0]=-600;
    if (n=="permute") std::reverse(area.begin(),area.end());
    if (n=="disabled") for (auto& s:area) s.enabled=true;
    if (n=="farthest") area.back().kind=Kind::used;
    auto m=Market::place(area,models,42,{{22,1,0},{25,2,0},{26,3,0},{23,4,50}}).value();
    auto s=agent(m.stands().front());
    const auto market=[&](){return catalogue(m,s,all,models);};
    if (n=="buyer") return !catalogue(m,agent(m.stands()[3]),all,models);
    if (n=="owner") { s.seller=0; return !market(); }
    if (n=="stale") { ++s.revision; return !market(); }
    if (n=="forged") { ++s.position[0]; return !market(); }
    if (n=="channel") { s.mafia=true; return !market(); }
    if (n=="missing") return !catalogue(m,s,{},models);
    if (n=="sold") return m.remove(22) && !market();
    if (n=="taken") return m.deliver(52,1) && market()->destination.node==49;
    if (n=="disabled") return !market();
    if (n=="tie" || n=="permute") return market()->destination.node==49;
    if (n=="farthest") { s=agent(m.stands()[2]); return !market(); }
    if (n=="used") {
        s=agent(m.stands()[1]);
        auto order=market().value();
        return order.title.used && !order.title.stolen && order.fee==300*money && order.selection.models.size()==1;
    }
    if (n=="coach") {
        auto f=models;
        f[1].kind=VehicleKind::semitrailer; f[2].mafia=true; f[3].trucker=false;
        return catalogue(m,s,all,f)->selection.models.size()==2;
    }
    auto q=market().value();
    if (n=="width") return q.selection.models.size()==3 && q.fee==900*money;
    if (n=="dealer") return !q.title.bits() && q.destination.node==52 && q.destination.district==5;
    if (n=="colours") return q.lists(1) && q.lists(2) && q.lists(3) && !q.lists(0);
    return n=="slice" && q.selection.models==market()->selection.models && q.source==s;
}

bool radio_case(Name n) {
    auto g=game();
    Radio radio;
    Radio::Peers peers;
    radio_peers(peers,nullptr,&*g.market(),0);
    const auto to=n=="mafia" || n=="moving" ? Channel::mafia : Channel::dealer;
    Location p=to==Channel::mafia ? gang : centre;
    auto call=[&](){return call_dealer(radio,p,peers,to);};
    auto talk=[&](){return sales_desk(radio,p,peers);};
    if (n=="empty") { peers.clear(); return call()==R::empty; }
    if (n=="self") { peers={{1,to,centre,0}}; return call()==R::empty; }
    if (n=="outside") { p[0]=-100.01; return call()==R::empty; }
    if (n=="edge") p[0]=-100.;
    if (n=="wrong") return call_dealer(radio,p,peers,Channel::police)==R::unavailable;
    if (n=="moving") peers={{129,to,p,4}};
    if (n=="booked") {
        CHECK(request(g)==D::reserved);
        radio_peers(peers,nullptr,&*g.market(),0); p=delivery;
        return call()==R::empty;
    }
    CHECK(call()==R::ok);
    if (n=="dealer" || n=="edge") return talk().value()==desk(g);
    if (n=="mafia") return talk().value()==desk(g,gang);
    if (n=="moving") {
        peers.front().position[0]+=9;
        auto a=talk().value();
        return a.position[0]==1009 && catalogue(*g.market(),a,all,models)->fee==broker_fee(a.position);
    }
    if (n=="cancel") return radio.press(RadioKey::back,1,p,peers)==R::ok && !talk();
    if (n=="revision") for (auto& s:peers) ++s.revision;
    else if (n=="leave") p[2]+=101;
    else if (n=="gone") peers.clear();
    else return false;
    return !talk() && radio.mode()==RadioMode::tuning;
}

bool order(Name n) {
    const Money commission=900*money;
    auto g=game(n=="poor" ? commission-1 : n=="exact" || n=="scarce" || n=="retry" ? commission : capital);
    const auto before=g.save({});
    const auto balance=owner(g).cash;
    const auto seed=g.market()->seed();
    if (n=="preview") return catalogue(*g.market(),desk(g),all,models) && before==g.save({});
    if (n=="decline") return g.order_vehicle(desk(g),1,all,models,false)==D::declined && before==g.save({});
    if (n=="poor") return request(g)==D::funds && before==g.save({});
    if (n=="wrong") return request(g,100)==D::unavailable && before==g.save({});
    if (n=="unlisted") return request(g,0)==D::unavailable && before==g.save({});
    if (n=="ordinary" || n=="cheap" || n=="rich") {
        const auto id=desk(g,old).revision;
        CHECK(id && g.buy_here(old,all,models)==D::bought);
        const auto used=Money(models[id].price)*650000;
        if (n=="ordinary") return g.title().bits()==1 && g.valuation().total()==used;
        if (n=="cheap") return owner(g).cash==balance+10000*money-used;
        const DealerCatalog back{{},{{0}}};
        return g.deal(back,models,{Deal::trade,0})==D::bought && owner(g).cash==balance && !g.title().used;
    }
    if (n=="clock") CHECK(g.wait(37,models));
    CHECK(request(g)==D::reserved);
    if (n=="clock") return g.collection()->issued==37;
    const auto pending=g.save({});
    if (n=="reserve") return g.garage()->reserved->id==2 && g.garage()->paid_fee==commission &&
        g.garage()->owned.id==0 && g.collection()->node==52;
    if (n=="debit") return owner(g).cash==balance-commission && g.market()->seed()==seed;
    if (n=="double") return request(g,3,true)==D::pending && g.save({})==pending;
    if (n=="direct") return g.deal(all,models,{Deal::collect})==D::pending && g.save({})==pending;
    if (n=="wrong_site") return g.buy_here(centre,all,models)==D::pending && g.save({})==pending;
    if (n=="outside") return g.buy_here({612.1,0,0},all,models)==D::unavailable && g.save({})==pending;
    if (n=="near") return g.buy_here({612,0,0},all,models)==D::bought;
    if (n=="exact") return !owner(g).cash;
    if (n=="check") return g.approach(delivery)->ordered && g.approach(delivery)->variant==2;
    if (n=="refresh") {
        auto m=*g.market();
        m.visit(10000000,{10000,10000,0});
        return m.nearest(delivery,10000000)->variant==2 && m.seed()!=seed;
    }
    if (n=="no_space") { auto m=*g.market(); return !m.deliver(49,4) && !m.deliver(52,1); }
    if (n=="scarce" || n=="retry") {
        CHECK(g.buy_here(delivery,all,models)==D::funds && g.save({})==pending);
        if (n=="scarce") return true;
        return g.post(2000*money) && g.buy_here(delivery,all,models)==D::bought && !owner(g).cash;
    }
    CHECK(g.buy_here(delivery,{},models)==D::bought);
    if (n=="bought") return g.garage()->owned.color==2 && !g.collection() && !g.garage()->reserved &&
        !g.garage()->paid_fee && !g.approach(delivery) && owner(g).cash==balance-2900*money;
    return n=="once" && g.buy_here(delivery,all,models)==D::unavailable && owner(g).cash==balance-2900*money;
}

bool mafia(Name n) {
    const auto cost=broker_fee(gang);
    const bool fail=n=="reject" || n=="advance" || n=="roll";
    auto g=game(n=="funds" ? cost-1 : capital,fail);
    const auto old_save=g.save({});
    auto m=*g.market();
    if (n=="funds") return request(g,3,true)==D::funds && old_save==g.save({});
    if (n=="decline") return g.order_vehicle(desk(g,gang),3,all,models,false)==D::declined && old_save==g.save({});
    const auto order_status=request(g,3,true);
    if (n=="reject") return order_status==D::scammed && !g.collection() && !g.garage()->reserved &&
        owner(g).cash==capital-cost && g.market()->stands().size()==5;
    if (n=="roll") return failed_order(m.order_draw()) && reload(g).market()->seed()==m.seed();
    if (n=="advance") {
        const auto prior=g.market()->seed();
        auto copy=reload(g);
        return request(g,2,true)==request(copy,2,true) && prior!=copy.market()->seed() && copy.save({})==g.save({});
    }
    CHECK(order_status==D::reserved);
    if (n=="delivery") return g.collection()->node==49 && g.collection()->title.stolen && owner(g).cash==capital-cost;
    const Location site=bays.back().position;
    CHECK(g.buy_here(site,all,models)==D::bought);
    if (n=="flags") return g.title().stolen && !g.title().used && !g.collection();
    if (n=="base") return g.valuation().base==5850*money && owner(g).cash==capital-cost+4150*money;
    if (n=="patrol" || n=="other") {
        auto run=job(service_stand::truck(),capital,0,item);
        if (n=="patrol") return !g.register_car(run);
        return Employment::start(models[3],capital)->register_car(run);
    }
    CHECK(g.deal(all,models,{Deal::trade,2})==D::bought);
    if (n=="clear") return !reload(g).title().bits() && g.valuation().base==12000*money;
    return n=="sale" && owner(g).cash==capital-cost-2000*money;
}

bool persistence(Name n) {
    auto g=game();
    if (n=="v3") return reload(g).save({})[4]==3;
    if (n=="combined") {
        CHECK(g.buy_here(old,all,models)==D::bought);
        CHECK(request(g,g.garage()->owned.id==2 ? 3 : 2)==D::reserved);
        const auto copy=reload(g);
        return copy.title().used && copy.collection() && !copy.collection()->title.bits();
    }
    if (n=="issue") CHECK(g.wait(11,models));
    CHECK(request(g)==D::reserved);
    if (n=="issue") return reload(g).collection()->issued==11;
    if (n=="pending") return reload(g).collection()->node==52;
    if (n=="ready") return reload(g).buy_here(delivery,all,models)==D::bought;
    if (n=="title") {
        CHECK(g.buy_here(delivery,all,models)==D::bought && g.buy_here(gang,all,models)==D::bought);
        return reload(g).title().stolen;
    }
    auto data=g.save({});
    if (n=="header") return data[4]==14 && data[12]==3 && data[20]==1 && data[24]==52;
    if (n=="repeat") return reload(reload(g)).save({})==data;
    const auto write=[&](std::size_t pos,std::uint32_t x) {
        for (unsigned i=0;i<4;++i) data[pos+i]=static_cast<std::uint8_t>(x>>(8*i));
    };
    if (n=="nesting") write(12,14);
    else if (n=="owner") write(16,4);
    else if (n=="ticket") write(20,5);
    else if (n=="no_ticket") write(20,0);
    else if (n=="node") write(24,22);
    else if (n=="future") write(28,1);
    else if (n=="count") write(36,4097);
    else if (n=="mismatch") write(data.size()-24,6);
    else if (n=="expiry") write(data.size()-12,1);
    else if (n!="checksum") return false;
    write(data.size()-4,session::detail::checksum({data.data(),data.size()-4}));
    if (n=="checksum") data[16]^=1;
    return std::holds_alternative<base::Diagnostic>(Employment::load({data.data(),data.size()},{},models,bays));
}

bool career(Name n) {
    auto g=Employment::start(models[0],capital).value();
    const bool staff=n=="switch" || n=="staff" || n=="back" || n=="save" || n=="swap_wait";
    if (staff) {
        // Earn the first licence only once for this group of independent cases.
        static const auto ready=[] {
            auto base=Employment::start(models[0],capital).value();
            earn(base);
            CHECK(base.invite(77,{models[2],fee,3*money,2*money,true}) &&
                  base.hire(77)==HireStatus::hired && base.open_competition(models,42));
            return base;
        }();
        g=ready;
        CHECK(g.populate(bays,models,42,{3,1,1,0}));
        CHECK(g.buy_here(gang,all,models)==D::bought);
        const auto previous=g.garage()->owned.id;
        const auto cash=owner(g).cash;
        CHECK(g.title().stolen && g.exchange(77,models));
        if (n=="switch") return !g.title().bits() && g.garage()->owned.id==2 && owner(g).cash==cash;
        if (n=="staff") return g.valuation().parts==3*money && g.roster().find(77)->terms.vehicle.id==previous;
        if (n=="save") return reload(g).save({})[4]==14;
        if (n=="swap_wait") CHECK(g.wait(15,models));
        auto copy=reload(g);
        return copy.exchange(77,models) && copy.title().stolen && copy.garage()->owned.id==previous;
    }
    CHECK(g.open_competition(models,42));
    Supply supply{};
    DepotMap map{};
    for (auto& town:map.metres) for (auto& p:town) p.fill(1000.);
    for (auto& group:supply) group={0};
    const std::vector<Product> goods{item};
    const std::vector<VehicleSpec> specs{service_stand::truck()};
    FreightDesk desk_now{DepotBoard::create(goods,supply,42,0,1357).value(),map,specs,
        [](unsigned code,unsigned target) {
            auto r=pw::road();
            r.from=depot_code(code); r.to=depot_code(target*100);
            r.receiver->store=target*100;
            return r;
        }};
    CHECK(g.collect(301,desk_now));
    const auto cab=g.control()->order->cab;
    const Location position{cab.x+(n=="elsewhere" ? 13 : 0),cab.y,cab.z};
    const ParkingSites lot{{22,Kind::market,1,position,true}};
    for (unsigned seed=0;seed<64;++seed) {
        auto next=g;
        CHECK(next.populate(lot,models,seed,{1,0,0,0}));
        if (next.approach(position)->variant) { g=std::move(next); break; }
    }
    const auto id=g.approach(position)->variant;
    const auto price=Money(models[id].price-models[0].price)*money;
    const auto loss=std::llround(g.control()->order->value*1.e6);
    CHECK(loss>0);
    if (n=="debt") CHECK(g.post(price-capital));
    const auto before=g.save({});
    const auto result=g.buy_here(position,all,models,nullptr,n!="cancel");
    if (n=="cancel") return result==D::declined && before==g.save({});
    if (n=="elsewhere") return result==D::unavailable && before==g.save({});
    CHECK(result==D::bought && !g.control()->order);
    if (n=="total") return owner(g).cash==capital-price-loss;
    if (n=="confirm") return !g.control()->human.speed && g.control()->human.gear==1 && g.garage()->owned.id==id;
    if (n=="debt") return owner(g).cash==-loss && !g.debt().checks.empty();
    return n=="no_order" && !reload(g,lot).control()->order;
}

bool counter(Name n) {
    using Action=Nearby::Action;
    auto g=Employment::start(models[0],capital).value();
    auto trip=job(service_stand::truck(),capital,0,item);
    auto panel=[&](){return dashboard(trip,&g);};
    if (n=="base") return panel().nearby->action==Action::load;
    if (n=="alone") return !dashboard(trip).nearby;
    const auto kind=n=="old" ? Kind::used : n=="stolen" ? Kind::stolen : Kind::market;
    const bool hire=n=="hire",collect=n=="collect";
    const ParkingSites area{{22,kind,0,centre,!collect},{23,Kind::market,0,gang,true}};
    CHECK(g.populate(area,models,42,{kind==Kind::market && !hire ? 1u : 0u,
        kind==Kind::used ? 1u : 0u,kind==Kind::stolen ? 1u : 0u,hire ? 1u : 0u}));
    if (collect) {
        const DealerCatalog one{{},{{1,2}}};
        CHECK(g.order_vehicle(desk(g,gang),1,one,models)==D::reserved);
        auto p=panel().nearby.value();
        return p.action==Action::collect && p.node==22 && p.variant==1 && p.price_micro==11000*money;
    }
    const auto* s=g.approach(centre);
    CHECK(s);
    const auto card=panel().nearby.value();
    if (hire) return card.action==Action::hire && !card.price_micro;
    CHECK(card.action==Action::buy && card.node==22 && card.variant==s->variant);
    const auto base=Money(models[card.variant].price);
    if (n=="old") return card.price_micro==base*650000;
    if (n=="stolen") return card.price_micro==base*450000;
    if (n=="dealer") return card.price_micro==base*money;
    if (n=="pump" || n=="workshop") {
        auto data=service_stand::catalog();
        data.sites[n=="pump" ? 0 : 1].centre=centre;
        CHECK(trip.enable_fuel() && trip.enable_stations(data,ShopMode::manual));
        trip.step(DepotAction::load);
        trip.step(DepotAction::none,DriveKey::release);
        return panel().nearby->action==(n=="pump" ? Action::pump : Action::workshop);
    }
    trip.step(DepotAction::load);
    if (n=="end") {
        trip.step(DepotAction::drop);
        return !panel().nearby;
    }
    for (unsigned i=0;i<1200 && trip.position()[0]<13;++i) trip.step();
    return n=="leave" && trip.position()[0]>=13 && !panel().nearby;
}

bool test(Name key) {
    const auto sep=key.find('.');
    if (sep==key.npos) return false;
    const auto group=key.substr(0,sep),n=key.substr(sep+1);
    if (group=="value") return value(n);
    if (group=="stock") return stock(n);
    if (group=="radio") return radio_case(n);
    if (group=="order") return order(n);
    if (group=="mafia") return mafia(n);
    if (group=="save") return persistence(n);
    if (group=="career") return career(n);
    if (group=="counter") return counter(n);
    return false;
}

int survey(const char* root,const char* goods_file,const char* vehicles,const char* vd,const char* prices) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods_file),formats::goods_limit);
    const auto products=std::get<std::vector<Product>>(assets::load_goods(goods_file,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    const auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    auto db=adapters::read_file(std::filesystem::u8path(vd),formats::dealers_limit);
    const auto data=std::get<DealerCatalog>(assets::load_dealers(vd,{db.data(),db.size()},f));
    auto pb=adapters::read_file(std::filesystem::u8path(prices),formats::shop_limit);
    const auto table=assets::shop_table(std::get<formats::ResourcePrices>(formats::parse_shop(prices,{pb.data(),pb.size()})));
    const auto area=assets::parking_sites(c);
    auto g=Employment::start(f[63],capital).value();
    CHECK(g.populate(area,f,42));
    std::set<unsigned> points;
    unsigned offers=0;
    for (const auto& seller:g.market()->stands()) if (!seller.hire_until) {
        const auto q=catalogue(*g.market(),agent(seller),data,f).value();
        points.insert(q.destination.node);
        ++offers;
    }
    std::cout << f.size() << ' ' << data.rows.size() << ' ' << data.models.size() << ' ' << area.size()
              << ' ' << offers << ' ' << points.size() << '\n';
    for (auto p:table.prices) std::cout << p << ' ';
    std::cout << '\n';
    for (const auto& family:data.models) for (auto id:family) {
        const auto& v=f.at(id);
        Condition state;
        state.slot=v.slot;
        for (unsigned i=0;i<19;++i) {
            state.equipment=Equipment::from_buttons(1u<<i).value();
            CHECK(appraise(v,{},&state,&table).parts==table.prices[i]*money);
        }
        std::cout << id << ' ' << v.slot << ' ' << v.color << ' ' << v.price;
        for (unsigned t=0;t<4;++t) std::cout << ' ' << appraise(v,Title::from(t)).total();
        std::cout << '\n';
    }
    const auto hidden=std::find_if(g.market()->stands().begin(),g.market()->stands().end(),
        [](const Stand& s){return Title::at(s.site.kind).stolen;});
    CHECK(hidden!=g.market()->stands().end());
    const auto broker=agent(*hidden);
    const auto q=catalogue(*g.market(),broker,data,f).value();
    CHECK(g.order_vehicle(broker,64,data,f)==D::scammed && g.order_vehicle(broker,64,data,f)==D::reserved);
    CHECK(g.buy_here(q.destination.position,data,f)==D::bought && g.title().stolen);
    const auto real=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(real!=products.end());
    const auto& v=f.at(64);
    const auto& spec=c.vehicles.at(v.slot);
    Order o;
    o.from="0101"; o.to="0200"; o.seed=1024;
    o.bill=Waybill{real->label(),spec.slot,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,*real};
    auto route=pw::road();
    route.marks={{{0,0,0},0},{{120,0,0},120000}};
    route.receiver->centre={120,0,0};
    route.legs.front().end_mm=120000;
    auto d=std::get<Delivery>(Delivery::create(o,std::move(route),spec));
    CHECK(d.enable_race({},{}) && d.enable_traffic(c.vehicles,f,1,pw::network()) &&
          d.enable_patrols(c.vehicles,f,{{0,0,25.,0.,120}}) && g.register_car(d));
    Condition initial;
    initial.slot=spec.slot;
    initial.damage_ppb[2]=250000000;
    auto service=service_stand::catalog();
    service.sites[1].centre=centre;
    service.table=table;
    CHECK(d.resume_fuel(initial) && d.enable_stations(service,ShopMode::manual));
    d.step(DepotAction::load);
    d.step(DepotAction::none,DriveKey::release);
    CHECK(d.race()->stream()->law().payments()==1 && !d.race()->stream()->wanted());
    const auto debit=d.police_spent_micro(),after_stop=d.balance_micro();
    const auto worn=dashboard(d,&g).vehicle_price.value();
    CHECK(d.shop({ShopAction::open})==ShopResult::ok && d.shop({ShopAction::all_repairs})==ShopResult::ok &&
          d.shop({ShopAction::option,17})==ShopResult::ok && d.shop({ShopAction::pay})==ShopResult::paid);
    const auto fixed=dashboard(d,&g).vehicle_price.value();
    while (!d.finished() && d.state().tick<6000) d.step();
    CHECK(d.success() && g.receive(d) && g.title().stolen);
    const auto bytes=g.save({});
    auto again=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},f,area));
    const auto quote=again.valuation(&table);
    CHECK(quote.complete && !again.valuation().complete && again.save({})==bytes);
    CHECK(again.deal(data,f,{Deal::trade,63})==D::unavailable && again.save({})==bytes);
    CHECK(again.deal(data,f,{Deal::trade,63},&table)==D::bought && !again.condition() && !again.title().bits());
    std::cout << debit << ' ' << after_stop << ' ' << worn << ' ' << fixed << ' ' << d.service_spent_micro()
              << ' ' << d.state().tick << ' ' << d.balance_micro() << ' ' << quote.parts << ' ' << quote.damage
              << ' ' << quote.total() << ' ' << owner(again).cash << '\n';
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==7 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5],argv[6]);
    return atomic_main(argc,argv,test);
}
