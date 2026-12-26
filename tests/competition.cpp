#include "population_stand.hpp"

#include <reht2/assets/dealers.hpp>
#include <reht2/assets/oil.hpp>
#include <reht2/formats/supply.hpp>
#include <reht2/session/career_tape.hpp>

#include <reht2/session/detail/record.hpp>
#include <cmath>

namespace {
using namespace population_stand;

const Stand& listing(const Employment& g,unsigned node) {
    for (const auto& s:g.market()->stands()) if (s.site.node==node) return s;
    CHECK(false);
}
unsigned received(const Employment& g) {
    unsigned total=0;
    for (const auto& row:g.haulers()) total+=row.second.delivered;
    return total;
}

void transfer(const Employment& g,const Fleet& f,const ParkingSites& places,CompanyInputs inputs,
              const std::filesystem::path& path) {
    const auto bytes=g.save(inputs);
    CHECK(!bytes.empty());
    const auto copy=Employment::load({bytes.data(),bytes.size()},inputs,f,places);
    CHECK(!copy.index() && std::get<Employment>(copy).save(inputs)==bytes);
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()),static_cast<std::streamsize>(bytes.size()));
    out.close();
    CHECK(out);
}

int season(const char* root,const char* goods,const char* vehicles,const char* supply,const char* folder) {
    const auto dest=std::filesystem::u8path(folder);
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    const auto places=assets::parking_sites(c);
    const auto map=std::get<DepotMap>(assets::oil_map(dir,c));
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    const auto raw=adapters::read_file(std::filesystem::u8path(supply),formats::supply_limit);
    const auto stock=std::get<formats::SupplyTable>(formats::supply_table(supply,{raw.data(),raw.size()}));
    CHECK(stock.catalogue==inputs.goods && stock.count==products.size());
    const auto route=[&](unsigned code,unsigned target)->std::optional<Itinerary> {
        Order o;
        o.from=depot_code(code); o.to=depot_code(100*target);
        o.bill.emplace().product.emplace().fuel=oil_gate(code);
        auto r=assets::plan(c,o,inputs.edition);
        if (r.index()) return {};
        auto road=std::get<Itinerary>(std::move(r));
        if (!connect_depots(road,map)) return {};
        return road;
    };
    constexpr unsigned seed=38;
    FreightDesk desk{DepotBoard::create(products,stock.stock,seed,0,key(raw)).value(),map,c.vehicles,route};
    auto g=Employment::start(f[64],40000*money).value();
    CHECK(g.open_competition(f,seed) && g.populate(places,f,seed) && g.launch(f,seed));
    const auto names=std::filesystem::u8path(vehicles).parent_path()/"vd.txt";
    const auto labels=adapters::read_file(names,formats::dealers_limit);
    const auto dealers=std::get<DealerCatalog>(assets::load_dealers(names.u8string(),{labels.data(),labels.size()},f));
    Money paid=0;
    unsigned field=0;
    auto line=[&](char kind,unsigned number,unsigned destination,Money gross,unsigned detail) {
        const auto ranks=g.table(f).value();
        std::cout << kind << ' ' << number << ' ' << destination << ' ' << gross << ' ' << detail
                  << ' ' << g.now() << ' ' << owner(g).cash << ' ' << owner(g).licences.count()
                  << ' ' << g.roster().employees(1) << ' ' << ranks.leaders.front().grams << ' ' << ranks.total
                  << ' ' << g.champion() << ' ' << received(g) << ' ' << g.consecutive_wins()
                  << ' ' << g.garage()->owned.slot << ' ' << field << ' ' << paid << std::endl;
        field=0;
        paid=0;
    };
    line('s',0,0,0,0);
    unsigned town=1,trips=0;
    for (unsigned step=0;step<160 && !g.champion();++step) {
        CHECK(!g.debt().bankrupt && owner(g).cash>0);
        if (const auto plan=g.next_hire(f)) {
            const auto pose=listing(g,plan->node).site.position;
            const auto before=owner(g).cash;
            const auto id=g.roster().accounts().rbegin()->first+1;
            const auto checkpoint=plan->wins() ? g.save(inputs) : Bytes{};
            CHECK(g.recruit(pose,f,map,seed+step)==HireStatus::hired);
            CHECK(before-owner(g).cash==plan->cost && g.table(f)->leaders.front().grams==plan->after);
            line('h',plan->node,plan->variant,plan->cost,id);
            if (plan->wins()) {
                auto copy=std::get<Employment>(Employment::load({checkpoint.data(),checkpoint.size()},inputs,f,places));
                transfer(copy,f,places,inputs,dest/"before.rhtc");
                CHECK(!copy.champion() && copy.next_hire(f)->node==plan->node);
                CHECK(copy.recruit(pose,f,map,seed+step)==HireStatus::hired);
                CHECK(g.champion()==1 && g.competition()->history.victory==g.now() &&
                      g.save(inputs)==copy.save(inputs) && !copy.update_standings(f));
                transfer(copy,f,places,inputs,dest/"after.rhtc");
            }
            continue;
        }
        // Buy a faster truck when the trade-in leaves enough for a contract.
        const auto power=[&](const Variant& v) {
            const auto& spec=c.vehicles.at(v.slot);
            return 6.28318530718*spec.peak_rev_s*spec.max_torque_nm/(spec.mass_kg+.5*v.capacity.kg);
        };
        auto best=power(g.garage()->owned);
        const Stand* sale=nullptr;
        for (const auto& s:g.market()->stands()) {
            if (s.ordered || s.hire_until || s.site.kind!=SiteKind::market) continue;
            const auto& v=f.at(s.variant);
            if (v.kind!=VehicleKind::lorry || !Showroom(dealers).select(s.variant) ||
                v.capacity.kg<8000 || !(power(v)>1.05*best) ||
                owner(g).cash+g.valuation().total()-appraise(v,{}).total()<=25000*money) continue;
            sale=&s;
            best=power(v);
        }
        if (sale) {
            const auto stand=*sale;
            const auto before=owner(g).cash;
            CHECK(g.buy_here(stand.site.position,dealers,f)==DealStatus::bought);
            line('b',stand.site.node,stand.variant,before-owner(g).cash,g.garage()->owned.slot);
        }
        const auto& truck=c.vehicles.at(g.garage()->owned.slot);
        CHECK(desk.board.advance(g.now()));
        // At the current town take the highest paying compatible offer.
        std::optional<DepotCard> card;
        for (unsigned i=1;i<=4;++i) {
            auto next=desk.board.preview(map,truck,town*100+i);
            if (!next || !desk.board.lookup(next->post.target*100+1,truck.body)) continue;
            if (!card || next->terms.lot.rate>card->terms.lot.rate) card=std::move(next);
        }
        if (!card) {
            CHECK(g.wait(DepotBoard::period,f,&desk));
            line('w',town,0,0,0);
            continue;
        }
        const auto& p=card->post;
        auto road=route(p.code,p.target).value();
        Order request;
        request.from=road.from; request.to=road.to;
        request.seed=seed+trips;
        request.bill=Waybill{p.goods.label(),truck.slot,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,p.goods};
        auto d=std::get<Delivery>(Delivery::create(request,std::move(road),truck));
        auto grid=select_carriers(c.vehicles,f,g.carriers(f),p.goods,*d.route().pricing,request.seed);
        field=static_cast<unsigned>(grid.size());
        CHECK(d.enable_race({},std::move(grid),Dispatch{0,request.seed},g.consecutive_wins()));
        CHECK(desk.board.take(map,truck,p.code,p.ticket).result==DepotResult::loaded);
        d.step(DepotAction::load);
        while (!d.finished() && d.state().tick<=d.deadline()) {
            d.step();
            if (d.state().tick%120 || d.finished() || d.balance_micro()<10000*money) continue;
            d.press_radio(RadioKey::toggle);
            if (const auto& peer=d.radio().selected();peer && peer->channel==Channel::rival &&
                d.press_radio(RadioKey::call)==Reception::ok && d.press_radio(RadioKey::yield)==Reception::ok)
                d.press_radio(RadioKey::confirm);
            if (d.radio().mode()!=RadioMode::off) d.press_radio(RadioKey::toggle);
        }
        if (!d.success()) std::cerr << request.from << " to " << request.to << " tick " << d.state().tick
            << " / " << d.deadline() << " phase " << unsigned(d.state().phase) << std::endl;
        CHECK(d.success() && d.state().received>0 && desk.board.finish_one(p.ticket));
        CHECK(g.receive(d,&f,&desk));
        paid=d.radio_spent_micro();
        ++trips;
        line('r',p.code,p.target,d.transaction_micro(),d.place());
        town=p.target;
    }
    CHECK(g.champion()==1 && trips && received(g));
    return 0;
}

struct Lot {
    Fleet f=fleet(106);
    ParkingSites bays=sites(5);
    Carriers pool;
    Competition ai;
    Market market;
    Lot():market(Market::place(bays,f,42,{{30,101,0},{31,103,0}}).value()) {
        f[101].price=4000;
        f[101].capacity.kg=2000;
        f[103].capacity.kg=1300;
        ordered();
    }
    void ordered() {
        market=Market::place(bays,f,42,{{30,101,0},{31,103,0}}).value();
        pool=drivers(f);
        ai=Competition{};
        CHECK(ai.open(f,0,42) && pool.size()==50);
    }
    bool buy(std::optional<unsigned> node=30) { return ai.shop(market,f,pool,41,{},node); }
    const Account& at(unsigned i) const { return *ai.firms.find(i); }
};

bool sales(Name n) {
    Lot t;
    auto& a=t.ai;
    auto& pool=t.pool;
    auto& f=t.f;
    auto& m=t.market;
    const auto price=3900*money;
    const auto cash=t.at(2).cash;
    const auto block=[&] {
        const auto count=m.stands().size(),wallet=a.firms.accounts().size();
        const auto seed=m.seed();
        CHECK(!t.buy() && m.stands().size()==count && wallet==a.firms.accounts().size());
        CHECK(!a.history.sales && !a.history.last.buyer && m.seed()==seed && a.history.replacements.empty());
        return true;
    };
    if (n=="unknown") return !t.buy(999);
    if (n=="withdraw") { CHECK(m.remove(30)); return block(); }
    if (n=="hire") { m=Market::place(t.bays,f,7,{{30,101,100}}).value(); return block(); }
    if (n=="reserved") {
        t.bays[0].enabled=false;
        m=Market::place(t.bays,f,7,{}).value();
        CHECK(m.deliver(30,101));
        return block();
    }
    if (n=="used" || n=="stolen" || n=="hidden") {
        t.bays[0].kind=n=="used" ? SiteKind::used : n=="stolen" ? SiteKind::stolen : SiteKind::hidden;
        t.ordered(); return block();
    }
    if (n=="duplicate") { m=Market::place(t.bays,f,4,{{30,0,0}}).value(); return block(); }
    if (n=="police" || n=="mafia" || n=="role" || n=="tractor" || n=="rear" || n=="car" ||
        n=="empty" || n=="heavy" || n=="smaller" || n=="same" || n=="badid" || n=="price") {
        auto& v=f[101];
        if (n=="police") v.police=true;
        if (n=="mafia") v.mafia=true;
        if (n=="role") v.trucker=false;
        if (n=="tractor") v.kind=VehicleKind::tractor;
        if (n=="rear") v.kind=VehicleKind::semitrailer;
        if (n=="car") v.kind=VehicleKind::car;
        if (n=="empty") v.capacity.m3=0;
        if (n=="heavy") v.capacity.kg=1000001;
        if (n=="smaller") v.capacity.kg=900;
        if (n=="same") v.capacity.kg=1000;
        if (n=="badid") v.id=500;
        if (n=="price") v.price=0;
        return block();
    }
    if (n=="absent") { f.resize(100); return block(); }
    if (n=="occupied" || n=="staff" || n=="boss" || n=="mismatch" || n=="debt" || n=="poor") {
        for (auto& c:pool) {
            if (n=="occupied") c.occupied=true;
            if (n=="staff") c.account=c.id+6;
            if (n=="boss") c.employer=1;
            if (n=="mismatch") ++c.variant;
            if (n=="debt") CHECK(a.firms.post(c.id,-cash-1));
            if (n=="poor") CHECK(a.firms.post(c.id,-cash+price-1));
        }
        return block();
    }
    if (n=="retained") {
        std::vector<DriverId> crew;
        for (const auto& c:pool) crew.push_back(c.id);
        CHECK(!a.shop(m,f,pool,44,crew) && m.stands().size()==2);
        return true;
    }
    if (n=="exact") {
        CHECK(a.firms.post(2,price-cash) && t.buy() && !t.at(2).cash);
        return true;
    }
    if (n=="credit" || n=="overflow") {
        f[101].price=70;
        if (n=="overflow") {
            for (const auto& c:pool) CHECK(a.firms.post(c.id,high-cash));
            return block();
        }
        CHECK(t.buy() && t.at(2).cash==cash+30*money && a.history.last.paid==-30*money);
        return true;
    }
    if (n=="counter") { a.history.sales=0xffffffffu; return !t.buy() && m.stands().size()==2; }
    if (n=="swap_order") std::reverse(pool.begin(),pool.end());
    if (n=="no_double") { CHECK(t.buy()); return !t.buy() && a.history.sales==1 && t.at(2).cash==cash-price; }
    if (n=="priority") { pool.front().occupied=true; return t.buy() && a.history.last.buyer==3 && t.at(2).cash==cash; }
    if (n=="own_tractor") { f[0].kind=VehicleKind::tractor; t.ordered(); return t.buy() && a.history.last.buyer==3; }
    if (n=="value") { f[103].capacity.kg=2000; return t.buy({}) && a.history.last.node==31; }
    if (n=="best") return t.buy({}) && a.history.last.node==30 && a.history.last.contenders==50;
    if (n=="smaller_wallet") { CHECK(a.firms.post(2,price-cash-1)); return t.buy() && a.history.last.buyer==3; }
    if (n=="skill") { f[36].capacity.kg=50; t.ordered(); return t.buy() && a.history.last.buyer==20; }
    const auto seed=m.seed();
    const auto before=standings(f,pool).value();
    CHECK(t.buy());
    const auto& b=a.history.last;
    if (n=="swap_order" || n=="first") return b.buyer==2 && b.before==0 && b.after==101;
    if (n=="stamp") return b.at==41 && b.node==30 && b.contenders==50;
    if (n=="paid") return b.paid==price && t.at(2).cash==cash-price;
    if (n=="removed") return !m.nearest(t.bays[0].position,41) && m.stands().size()==1;
    if (n=="untouched") return m.nearest(t.bays[1].position,41)->variant==103 && m.seed()==seed;
    if (n=="others") return std::all_of(pool.begin()+1,pool.end(),[&](auto& c){return t.at(c.id).cash==cash && t.at(c.id).terms.vehicle.id==c.variant;});
    if (n=="link") return pool.front().variant==101 && t.at(2).terms.vehicle.id==101;
    if (n=="share") return standings(f,pool)->share(2)>before.share(2) && standings(f,pool)->total==before.total+1000000;
    if (n=="restock") { m.replenish(42,{},Population{2,0,0,0}); return m.stands().size()==2; }
    return false;
}


bool recruitment(Name n) {
    Lot t;
    auto& ai=t.ai;
    auto& a=ai.firms;
    const auto ranks=standings(t.f,t.pool).value();
    const auto& car=t.f[2];
    const auto wage=ranks.advance(car).value();
    const auto cost=Candidate{car,wage}.cost().value();
    const auto wallet=t.at(2).cash;
    auto invite=[&](unsigned boss=2,unsigned person=3,unsigned when=22,unsigned forbidden=0) {
        return ai.offer(boss,person,when,t.pool,ranks,forbidden);
    };
    if (n=="unknown") return invite(77)==HireStatus::unknown && invite(2,56)==HireStatus::unknown;
    if (n=="self") return invite(2,2)==HireStatus::self;
    if (n=="no_right") return invite()==HireStatus::no_licence && t.at(3).terms.fee==1;
    CHECK(a.receive(2,wallet,wallet,0,60,2));
    if (n=="employed" || n=="human" || n=="cargo" || n=="reserved") {
        if (n=="employed") t.pool[1].account=73;
        if (n=="human") t.pool[0].account=17;
        if (n=="cargo") t.pool[1].occupied=true;
        if (n=="reserved") t.pool[0].occupied=true;
        return invite()==HireStatus::busy && t.at(2).licences.count()==2 && t.at(3).cash==wallet;
    }
    if (n=="late") return invite(2,3,61)==HireStatus::no_licence && !a.employees(2);
    if (n=="due") return invite(2,3,60)==HireStatus::hired;
    if (n=="logo") return invite(2,3,22,9)==HireStatus::no_logo;
    if (n=="reserve_logo") return invite(2,3,22,1)==HireStatus::hired && t.at(2).logo>1;
    if (n=="exact" || n=="poverty" || n=="enough") {
        const auto cash=n=="exact" ? cost : n=="poverty" ? cost-1 : cost+1;
        CHECK(a.post(2,cash-wallet));
        if (n=="enough") return invite()==HireStatus::hired && t.at(2).cash==1;
        return invite()==HireStatus::funds && t.at(2).cash==cash && t.at(2).licences.count()==2 &&
               t.at(3).cash==wallet && t.at(3).terms.fee==1 && !t.at(3).employer;
    }
    if (n=="overflow") {
        CHECK(a.post(3,high-wallet));
        return invite()==HireStatus::overflow && t.at(3).cash==high && t.at(2).cash==wallet;
    }
    if (n=="notice" || n=="prior" || n=="earlier") ai.history.staff={3,17,0,n=="earlier" ? 23u : 22u};
    if (n=="earlier") return invite()==HireStatus::busy && !t.at(3).employer;
    CHECK(invite()==HireStatus::hired);
    const auto& change=ai.history.staff;
    if (n=="notice") return change.account==17 && change.company==2 && change.joined==22 && change.fee==wage;
    if (n=="prior") return change.left==22 && change.carrier==3 && !change.dismissed;
    if (n=="advance") return t.at(3).terms.fee==wage && t.at(3).credit==std::uint64_t(wage)*Companies::period_mm;
    if (n=="cash") return t.at(2).cash==wallet-cost && t.at(3).cash==wallet+cost;
    if (n=="count") return t.at(2).licences.count()==1 && a.employees(2)==1 && t.at(3).employer==2;
    if (n=="same") return invite()==HireStatus::busy && a.employees(2)==1;
    if (n=="other") return invite(4,3)==HireStatus::busy && t.at(3).employer==2;
    if (n=="leader") return invite(4,2)==HireStatus::busy;
    if (n=="subcontract") return invite(3,4)==HireStatus::busy;
    if (n=="twice") return invite(2,4)==HireStatus::hired && !t.at(2).licences.count() && a.employees(2)==2;
    if (n=="share") {
        ai.assign(t.pool);
        const auto new_table=standings(t.f,t.pool).value();
        return new_table.total==ranks.total && new_table.share(2)==.04 && !new_table.share(3) && t.pool[1].employer==2;
    }
    CHECK(a.receive(4,wallet,wallet,1,55));
    CHECK(invite(4,3)==HireStatus::busy && t.at(4).licences.count()==1);
    const auto move=a.release(2,3);
    CHECK(move.status==ReleaseStatus::released && move.returned==asset && invite(4,3,51)==HireStatus::hired);
    if (n=="rehire") return t.at(3).employer==4 && !t.at(2).logo && t.at(4).logo;
    if (n=="payroll") return t.at(3).cash==wallet+cost+wage && t.at(4).cash==wallet-cost && t.at(2).cash==wallet-wage;
    if (n=="old_firm") return a.release(2,3).status==ReleaseStatus::inactive;
    if (n=="beneficiary") return a.settle_order(3,asset) && t.at(4).cash==wallet-wage && t.at(2).cash==wallet-wage;
    return false;
}

struct DealWorld:World {
    DealWorld() {
        f=fleet(106);
        for (auto& v:f) if (v.id%2 || v.id>=100) {
            v.price=4000;
            v.capacity.kg=2000;
        }
    }
    Employment market(bool auto_shop=false) const {
        auto g=start(false);
        CHECK(g.launch(f,42,auto_shop));
        return g;
    }
    Stand sale(const Employment& g) const {
        for (const auto& s:g.market()->stands()) if (s.site.kind==SiteKind::market &&
            !s.hire_until && f[s.variant].capacity.kg>1000) return s;
        CHECK(false);
    }
    Employment sold() const {
        auto g=market();
        CHECK(g.buyers(sale(g).site.position,f));
        return g;
    }
};

bool showroom(Name n) {
    DealWorld w;
    const auto& f=w.f;
    auto g=w.market();
    const auto stand=w.sale(g);
    const auto spot=stand.site.position;
    const auto initial=g.save({});
    const auto ranks=g.table(f).value();
    if (n=="inactive") {
        auto x=w.start(false);
        return !x.buyers(w.sale(x).site.position,f);
    }
    if (n=="away") return !g.buyers({10000,0,0},f) && g.save({})==initial;
    if (n=="disabled") return g.wait(3601,f) && !g.competition()->history.sales;
    if (n=="mode" || n=="boundary" || n=="automatic" || n=="split" || n=="again") {
        auto k=w.market(true);
        if (n=="mode") return k.save({})[4]==18 && w.copy(k).competition()->history.buyers;
        CHECK(k.wait(3599,f) && !k.competition()->history.sales);
        if (n=="boundary") return k.wait(1,f) && k.competition()->history.last.at==3600;
        CHECK(k.wait(2,f) && k.competition()->history.sales==1);
        if (n=="automatic") return k.competition()->history.last.at==3600 && k.table(f)->total==ranks.total+1000000;
        auto y=w.market(true);
        CHECK(y.wait(3601,f));
        if (n=="split") return k.save({})==y.save({});
        auto z=w.copy(k);
        return k.wait(7200,f) && z.wait(7200,f) && z.save({})==k.save({}) && k.competition()->history.sales>=2;
    }
    DealerCatalog choices;
    choices.models={{stand.variant}};
    choices.rows={{"test","Truck",stand.variant}};
    if (n=="player_first") return g.buy_here(spot,choices,f)==DealStatus::bought &&
        !g.buyers(spot,f) && !g.competition()->history.sales && g.garage()->owned.id==stand.variant;
    CHECK(g.buyers(spot,f));
    const auto& h=g.competition()->history;
    const auto& b=h.last;
    if (n=="ai_first") return g.buy_here(spot,choices,f)==DealStatus::unavailable && !g.garage()->owned.id;
    if (n=="once") return !g.buyers(spot,f) && h.sales==1;
    if (n=="at") return !b.at && b.node==stand.site.node && b.after==stand.variant;
    if (n=="cost") return b.paid==3900*money && owner(g).cash==capital &&
        g.competition()->firms.find(b.buyer)->cash==Competition::starting_cash-b.paid;
    if (n=="candidate") return b.contenders==30 && g.haulers().count(b.buyer);
    if (n=="total") return g.table(f)->total==ranks.total+1000000 && g.table(f)->share(1)<ranks.share(1);
    if (n=="history") return h.replacements.size()==1 && h.replacements.at(b.buyer)==stand.variant;
    if (n=="stand") return !g.approach(spot) && g.market()->stands().size()==54;
    if (n=="refill") return g.wait(3600,f) && g.market()->stands().size()==55 && g.competition()->history.sales==1;
    if (n=="stable") return g.save({})==w.sold().save({});
    if (n=="identity") {
        const auto pool=w.copy(g).carriers(f);
        const auto& buyer=pool.at(b.buyer-2);
        return pool.size()==50 && buyer.id==b.buyer && buyer.variant==b.after && !buyer.account;
    }
    if (n=="job" || n=="resume") {
        auto other=w.copy(g);
        auto desk=w.desk(),desk2=w.desk();
        const auto buyer=b.buyer;
        CHECK(g.wait(15,f,&desk) && g.haulers().at(buyer).run);
        if (n=="job") return g.competition()->firms.find(buyer)->terms.vehicle.id==stand.variant;
        return other.wait(15,f,&desk2) && other.save({})==g.save({}) && w.copy(g).now()==15;
    }
    return false;
}

bool files(Name n) {
    static const DealWorld w;
    static const auto sold=w.sold().save({});
    auto bytes=sold;
    const auto bad=[&] {
        const auto v=session::detail::checksum({bytes.data(),bytes.size()-4});
        for (unsigned i=0;i<4;++i) bytes[bytes.size()-4+i]=std::uint8_t(v>>(8*i));
        return Employment::load({bytes.data(),bytes.size()},{},w.f,w.places).index()!=0;
    };
    if (n=="version") return bytes[4]==18 && bytes[12]==15 && bytes[108]==1;
    if (n=="old") return w.market().save({})[4]==15;
    if (n=="short") return !valid_company_file({bytes.data(),bytes.size()-1});
    if (n=="checksum") { bytes[16]^=1; return !valid_company_file({bytes.data(),bytes.size()}); }
    if (n=="catalogue") return Employment::load({bytes.data(),bytes.size()},{42},w.f,w.places).index()!=0;
    if (n=="repeat") return w.copy(w.sold()).save({})==sold;
    if (n=="flags") bytes[16]=2;
    else if (n=="nested") bytes[12]=18;
    else if (n=="unpopulated") bytes[12]=14;
    else if (n=="future") bytes[32]=1;
    else if (n=="champion") bytes[20]=1;
    else if (n=="no_sales") bytes[28]=0;
    else if (n=="wrong_driver") bytes[40]=1;
    else if (n=="site") bytes[44]=255;
    else if (n=="source") bytes[48]=254;
    else if (n=="destination") bytes[52]^=1;
    else if (n=="same") bytes[48]=bytes[52];
    else if (n=="empty") bytes[56]=0;
    else if (n=="many") bytes[56]=51;
    else if (n=="amount") bytes[60]^=1;
    else if (n=="worker") bytes[68]=1;
    else if (n=="account") bytes[72]=10;
    else if (n=="employer") bytes[76]=2;
    else if (n=="fired") bytes[80]=2;
    else if (n=="departure") bytes[84]=1;
    else if (n=="return") bytes[92]=1;
    else if (n=="fee") bytes[100]=1;
    else if (n=="count") bytes[108]=51;
    else if (n=="missing") bytes[108]=0;
    else if (n=="owner") bytes[112]=1;
    else if (n=="outside") bytes[112]=52;
    else if (n=="model") bytes[116]^=2;
    else if (n=="excess") bytes[119]=127;
    else return false;
    return bad();
}

struct Career:World {
    unsigned candidate=0;
    explicit Career(double payload=1000.) {
        f=fleet(50);
        map.sites.push_back({17,100,{{0,0,0},1,0,10,10,2,100},0,true});
        const auto initial=start();
        for (const auto& s:initial.market()->stands()) if (s.hire_until && s.variant) {
            candidate=s.variant;
            break;
        }
        CHECK(candidate);
        f[candidate].capacity.kg=payload;
    }
    Employment ready() const {
        auto g=start();
        auto d=firm_stand::job(specs[0],owner(g).cash,0,item);
        d.step(DepotAction::load);
        while (!d.finished() && d.state().tick<14000) d.step();
        CHECK(d.success() && g.receive(d,&f) && owner(g).licences.count()==1 && g.next_hire(f));
        return g;
    }
    void sign(Employment& g) const {
        const auto node=g.next_hire(f)->node;
        const auto position=listing(g,node).site.position;
        CHECK(g.recruit(position,f,map,42)==HireStatus::hired);
    }
};

bool career(Name n) {
    static const Career w(50000.);
    static const auto initial=w.ready();
    const auto& f=w.f;
    auto g=initial;
    const auto plan=g.next_hire(f).value();
    const auto offer=listing(g,plan.node);
    const auto start=owner(g).cash;
    const auto before=g.table(f).value();
    if (n=="start") return !w.start().next_hire(f);
    if (n=="single") return g.consecutive_wins()==1 && owner(g).licences.count()==1;
    if (n=="empty") return !Employment::start(f[0],start)->next_hire(f);
    if (n=="rank") return before.total==100000000 && !before.winner && before.share(1)==.01;
    if (n=="preview") return plan.wins() && plan.total==before.total && plan.after==51000000;
    if (n=="variant") return plan.variant==offer.variant && plan.variant==w.candidate;
    if (n=="duration") return plan.until==offer.hire_until && plan.until>g.now();
    if (n=="expense") return plan.advance==before.advance(f[offer.variant]) && plan.cost==asset+plan.advance;
    if (n=="read_only") return g.save({})==initial.save({});
    if (n=="repeat") return w.copy(g).next_hire(f)->node==plan.node;
    if (n=="expired") return g.wait(*owner(g).licences.last()+1-g.now(),f) && !g.next_hire(f);
    if (n=="empty_cash") return g.post(-start) && !g.next_hire(f);
    if (n=="exact") return g.post(plan.cost-start) && !g.next_hire(f);
    if (n=="one") return g.post(plan.cost+1-start) && g.next_hire(f)->wins();
    if (n=="off_map") return g.recruit(offer.site.position,f,{},42)==HireStatus::unknown && g.save({})==initial.save({});
    if (n=="below") {
        Career short_by_one(49999.999);
        auto m=short_by_one.ready();
        CHECK(!m.next_hire(short_by_one.f)->wins());
        short_by_one.sign(m);
        return !m.champion() && m.table(short_by_one.f)->leaders.front().grams==50999999;
    }
    w.sign(g);
    if (n=="cost") return owner(g).cash==start-plan.cost && g.roster().find(2)->cash==plan.cost;
    if (n=="logo") return owner(g).logo && g.roster().employees(1)==1;
    if (n=="consume") return !owner(g).licences.count() && !g.next_hire(f);
    if (n=="vehicle") return g.roster().find(2)->terms.vehicle.id==plan.variant;
    if (n=="empty_stand") return !g.approach(offer.site.position) && g.market()->stands().size()==54;
    if (n=="contract") return g.roster().find(2)->terms.indexed && g.roster().find(2)->terms.fee==plan.advance;
    if (n=="threshold") return g.table(f)->share(1)==.51 && g.champion()==1 && g.table(f)->winner==1;
    const auto at=initial.now();
    if (n=="stamp") return at==g.now() && g.competition()->history.victory==at;
    if (n=="once") return !g.update_standings(f) && g.champion()==1;
    if (n=="marked") return g.save({})[4]==18 && w.copy(g).champion()==1;
    if (n=="release") return g.dismiss(2).status==ReleaseStatus::released && !g.table(f)->winner &&
        w.copy(g).champion()==1 && !g.update_standings(f);
    if (n=="timer") return g.wait(3601,f) && w.copy(g).competition()->history.victory==at;
    if (n=="restore") {
        auto other=w.copy(initial);
        w.sign(other);
        return other.save({})==g.save({});
    }
    return false;
}

bool exit_job(Name n) {
    static const Career w;
    static const auto ready=w.ready();
    auto g=ready;
    const auto& f=w.f;
    w.sign(g);
    const auto field=g.carriers(f);
    const auto found=std::find_if(field.begin(),field.end(),[](auto& c){return c.account==2;});
    CHECK(found!=field.end());
    const auto id=found->id;
    const auto before=g.save({});
    if (n=="decline") return g.dismiss(2,false).status==ReleaseStatus::declined && g.save({})==before;
    if (n=="unknown") return g.dismiss(200).status==ReleaseStatus::inactive && g.save({})==before;
    if (n=="bound") return g.competition()->history.staff.carrier==0 && g.haulers().count(id);
    if (n=="tied" || n=="period" || n=="automatic" || n=="resume" || n=="retained" || n=="liquid") {
        auto long_road=w;
        for (auto& town:long_road.map.metres) for (auto& bay:town) bay.fill(11000.);
        auto desk=long_road.desk();
        desk.plan=[](unsigned code,unsigned target) {
            auto r=path(code,target);
            r.marks.back().xyz[0]=10012.;
            r.marks.back().mm=r.legs.back().end_mm=10012000;
            r.receiver->centre[0]=10012.;
            return r;
        };
        const auto* driver=g.roster().find(2);
        const auto rate=g.table(f)->advance(driver->terms.vehicle).value();
        const auto steps=driver->credit/rate*Haul::units/Haul::step_units;
        CHECK(g.wait(1+steps,f,&desk));
        if (n=="tied") return g.dismiss(2).status==ReleaseStatus::declined && !g.competition()->history.staff.carrier;
        if (n=="period") return g.roster().find(2)->credit<static_cast<std::uint64_t>(rate)*116 &&
            g.roster().find(2)->employer==1 && g.haulers().at(id).run->metres()<10000.;
        CHECK(g.post(1-owner(g).cash) && g.wait(1,f) && !g.roster().find(2)->employer);
        const auto& departure=g.competition()->history.staff;
        if (n=="automatic") return !departure.dismissed && departure.left==g.now() && departure.carrier==id;
        if (n=="resume") return w.copy(g).competition()->history.staff.account==2;
        if (n=="retained") return g.haulers().at(id).run && !g.exchange(2,f);
        return !owner(g).logo && !g.roster().employees(1);
    }
    const auto cash=owner(g).cash;
    const auto at=g.now();
    CHECK(g.dismiss(2).status==ReleaseStatus::released);
    const auto& move=g.competition()->history.staff;
    if (n=="who") return move.carrier==id && move.account==2 && move.dismissed;
    if (n=="when") return move.left==at && !move.company && !move.joined && !move.fee;
    if (n=="refund") return owner(g).cash==cash+asset && !owner(g).logo;
    if (n=="standings") return g.table(f)->share(1)==1./51 && !g.champion();
    if (n=="inactive") return g.dismiss(2).status==ReleaseStatus::inactive && !g.exchange(2,f);
    if (n=="saved") return w.copy(g).competition()->history.staff.dismissed;
    if (n=="unchanged") return g.wait(3601,f) && g.competition()->history.staff.left==at && !g.competition()->history.staff.company;
    return false;
}

// Award a real licence to a rival before the first legal recruiting
// window. The player's employee cannot be approached until released.
struct Transfer:Career {
    Employment previous,joined;
    unsigned rival=0,worker=0;
    std::uint64_t when=0;
    explicit Transfer(unsigned seed):previous(Employment::start(f[0],capital).value()),joined(previous) {
        auto& g=previous;
        CHECK(g.open_competition(f,seed) && g.populate(places,f,45) && g.launch(f,45));
        CHECK(g.wait(1500*hz,f));
        auto win=firm_stand::job(specs[0],owner(g).cash,0,item);
        win.step(DepotAction::load);
        while (!win.finished() && win.state().tick<14000) win.step();
        CHECK(g.receive(win,&f) && g.next_hire(f));
        sign(g);
        for (auto c:g.carriers(f)) {
            if (c.account==2) worker=c.id;
            else if (!c.occupied && !rival) rival=c.id;
        }
        CHECK(worker && rival && worker!=rival);
        const auto vehicle=g.competition()->firms.find(rival)->terms.vehicle.id;
        std::vector<Entrant> grid{{specs[0],1,Location{160,0,0},{},vehicle,rival}};
        auto lose=firm_stand::job(specs[0],owner(g).cash,g.consecutive_wins(),item,&grid);
        lose.step(DepotAction::load);
        while (!lose.finished() && lose.state().tick<14000) lose.step();
        CHECK(lose.success() && lose.place()==2 && g.receive(lose,&f));
        CHECK(g.competition()->firms.find(rival)->licences.count()==1 && g.roster().find(2)->employer==1);
        CHECK(g.dismiss(2).status==ReleaseStatus::released);
        CHECK(g.wait(g.competition()->next-g.now(),f));
        joined=g;
        when=g.now()+1;
        CHECK(joined.wait(1,f));
    }
};

bool transfer_job(Name n) {
    static const Transfer w(30);
    const auto& g=w.joined;
    const auto& before=w.previous;
    const auto& a=g.competition()->firms;
    const auto& old=before.competition()->firms;
    const auto& h=g.competition()->history.staff;
    const auto id=w.worker,boss=w.rival;
    const auto next=g.table(w.f).value();
    if (n=="locked") return !before.competition()->history.staff.company && !old.find(id)->employer;
    if (n=="deadline") return h.joined==w.when && before.now()+1==h.joined && h.left<h.joined;
    if (n=="employee") return h.dismissed && h.carrier==id && h.account==2 && h.company==boss;
    if (n=="logo") return a.find(boss)->logo && !a.find(id)->logo && !owner(g).logo;
    if (n=="licence") return !a.find(boss)->licences.count() && old.find(boss)->licences.count()==1;
    if (n=="cost") return old.find(boss)->cash-a.find(boss)->cash==asset+h.fee && h.fee>0;
    if (n=="paid") return a.find(id)->cash-old.find(id)->cash==asset+h.fee && a.find(id)->terms.fee==h.fee;
    if (n=="no_debit") return owner(g).cash==owner(before).cash && !g.roster().find(2)->employer;
    if (n=="one_job") return a.employees(boss)==1 && !g.roster().employees(1);
    if (n=="share") return next.share(boss)==2./51 && !next.share(id) && next.share(1)==1./51;
    if (n=="title") return old.find(id)->terms.vehicle.id==a.find(id)->terms.vehicle.id && g.haulers().count(id);
    if (n=="lock_cab") { auto next_game=g; return !next_game.exchange(2,w.f) && next_game.dismiss(2).status==ReleaseStatus::inactive; }
    if (n=="file") return w.copy(g).competition()->history.staff.company==boss;
    if (n=="replay") { auto other=w.copy(before); return other.wait(1,w.f) && other.save({})==g.save({}); }
    if (n=="later") { auto other=w.copy(g); return other.wait(1,w.f) && other.competition()->history.staff.joined==w.when; }
    return false;
}

bool championship(Name n) {
    DealWorld w;
    const auto pick=w.sale(w.market());
    const bool player=n=="player" || n=="below" || n=="final_cost";
    w.f[pick.variant].capacity.kg=(n=="below" || n=="loss") ? 52040.816 : 52040.817;
    auto g=w.market();
    CHECK(g.wait(17,w.f) && !g.champion());
    if (player) {
        DealerCatalog catalog;
        catalog.models={{pick.variant}};
        catalog.rows={{"test","Truck",pick.variant}};
        CHECK(g.buy_here(pick.site.position,catalog,w.f)==DealStatus::bought);
        if (n=="below") return !g.champion() && !g.table(w.f)->winner;
        if (n=="final_cost") return owner(g).cash==capital-3900*money && g.competition()->history.victory==17;
        return g.champion()==1 && w.copy(g).champion()==1;
    }
    CHECK(g.buyers(pick.site.position,w.f));
    if (n=="loss") return !g.champion() && !g.table(w.f)->winner;
    const auto& record=g.competition()->history;
    const auto id=record.last.buyer;
    if (n=="ai") return g.champion()==id && id>1 && !g.next_hire(w.f);
    if (n=="clock") return record.last.at==17 && record.victory==17 && g.champion()==id;
    if (n=="once") return !g.update_standings(w.f) && g.champion()==id;
    if (n=="reopen") return w.copy(g).champion()==id && w.copy(g).table(w.f)->winner==id;
    if (n=="after") return g.wait(3600,w.f) && g.champion()==id && g.competition()->history.victory==17;
    if (n=="transfer") return g.table(w.f)->leaders.front().grams==1000000 && g.table(w.f)->share(id)>=.51;
    return false;
}

bool run(Name key) {
    const auto at=key.find('.');
    if (at==Name::npos) return false;
    const auto group=key.substr(0,at),test=key.substr(at+1);
    if (group=="sales") return sales(test);
    if (group=="recruitment") return recruitment(test);
    if (group=="showroom") return showroom(test);
    if (group=="files") return files(test);
    if (group=="career") return career(test);
    if (group=="exit_job") return exit_job(test);
    if (group=="transfer_job") return transfer_job(test);
    if (group=="championship") return championship(test);
    return false;
}


} // namespace
int main(int argc,char** argv) {
    if (argc==7 && Name(argv[1])=="--season") return season(argv[2],argv[3],argv[4],argv[5],argv[6]);
    return atomic_main(argc,argv,run);
}
