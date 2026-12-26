#include "firm_stand.hpp"

namespace {
using namespace firm_stand;
Companies accounts(Money start=capital,Money wallet=0,Money equipment=0,Money cargo=0) {
    Companies c;
    Licences licenses;
    CHECK(licenses.grant(0,200) && licenses.grant(0,500));
    CHECK(c.add(1,start,{},licenses) && c.add(2,wallet,{fleet()[1],fee,equipment,cargo}));
    CHECK(c.hire(1,2,10)==HireStatus::hired);
    return c;
}
bool settlements(Name n) {
    if (n.substr(0,4)!="pay_") return false;
    auto c=accounts();
    const auto& a=*c.find(1);
    const auto& b=*c.find(2);
    const auto before=a.cash;
    if (n=="pay_return") {
        CHECK(c.release(1,2).returned==asset && a.cash==capital-fee && b.cash==fee);
    } else if (n=="pay_license") {
        CHECK(c.dismiss(1,2) && a.licences.count()==1 && a.licences.first()==500u && !a.logo);
    } else if (n=="pay_cancel") {
        CHECK(c.release(1,2,false).status==ReleaseStatus::declined && b.employer==1 && a.cash==before);
    } else if (n=="pay_wrong") {
        CHECK(!c.dismiss(0,2) && !c.dismiss(2,1) && !c.dismiss(1,1) && !c.dismiss(1,3) && a.cash==before);
    } else if (n=="pay_again") {
        CHECK(c.dismiss(1,2) && !c.dismiss(1,2) && a.cash==capital-fee && b.cash==fee);
    } else if (n=="pay_hire") {
        CHECK(c.dismiss(1,2) && c.hire(1,2,11)==HireStatus::hired && !a.licences.count());
        CHECK(c.dismiss(1,2) && b.cash==2*fee && a.cash==capital-2*fee);
    } else if (n=="pay_loss") {
        CHECK(c.release(1,2,true,true).status==ReleaseStatus::released && a.cash==before && b.cash==asset+fee && !b.employer);
    } else if (n=="pay_short" || n=="pay_debit" || n=="pay_empty") {
        Money rest=n=="pay_short" ? 1 : n=="pay_empty" ? 0 : -101;
        auto f=accounts(capital,rest-asset-fee);
        auto r=f.release(1,2);
        CHECK(r.returned==rest && f.find(1)->cash==before+rest && f.find(2)->cash==0);
    } else if (n=="pay_equipment") {
        auto f=accounts(capital,17,321,123);
        CHECK(f.release(1,2).returned==asset+444 && f.find(1)->cash==capital-fee && f.find(2)->cash==fee+17);
    } else if (n=="pay_renew") {
        CHECK(c.travel(2,30000001).renewals==3 && c.release(1,2).returned==asset);
        CHECK(a.cash==capital-4*fee && b.cash==4*fee && !b.used_mm);
    } else if (n=="pay_end" || n=="pay_cross") {
        auto f=accounts(asset+fee+1);
        CHECK(f.travel(2,10000000).status==WorkStatus::active);
        if (n=="pay_end") CHECK(f.find(2)->used_mm==10000000 && f.find(1)->cash==1);
        else {
            const auto result=f.travel(2,1);
            CHECK(result.status==WorkStatus::left && result.returned==asset && f.find(1)->cash==asset+1);
            CHECK(!f.find(2)->employer && !f.find(2)->used_mm && !f.find(1)->logo && !f.settle_order(2,1));
        }
    } else if (n=="pay_pair" || n=="pay_both") {
        auto f=accounts(2*(asset+fee)+1);
        CHECK(f.add(3,n=="pay_both" ? -asset-fee : 0,{fleet()[2],fee}));
        CHECK(f.hire(1,3,11)==HireStatus::hired);
        CHECK(f.travel(3,10000001).status==WorkStatus::left && f.find(1)->logo);
        CHECK(f.travel(2,10000001).status==(n=="pay_both" ? WorkStatus::left : WorkStatus::active));
        CHECK(f.employees(1)==(n=="pay_both" ? 0u : 1u));
    } else if (n=="pay_overflow") {
        CHECK(c.settle_order(2,high-before) && c.release(1,2).status==ReleaseStatus::overflow);
        CHECK(a.cash==high && b.cash==asset+fee && b.employer==1 && a.logo);
    } else if (n=="pay_underflow" || n=="pay_travel_overflow") {
        auto f=accounts(capital,-asset-fee-2);
        CHECK(f.settle_order(2,-before) && f.settle_order(2,low));
        if (n=="pay_underflow") CHECK(f.release(1,2).status==ReleaseStatus::overflow);
        else CHECK(f.travel(2,20000000).status==WorkStatus::overflow);
        CHECK(f.find(1)->cash==low && f.find(2)->cash==-2 && f.find(2)->employer==1);
    } else if (n=="pay_leave_once") {
        auto f=accounts(asset+fee+1);
        CHECK(f.travel(2,10000001).returned==asset && !f.travel(2,20000000).returned);
        CHECK(!f.dismiss(1,2) && f.find(1)->cash==asset+1);
    } else return false;
    return true;
}

bool ratings(Name n) {
    if (n.substr(0,5)!="rank_") return false;
    auto f=fleet();
    Carriers field{{1,0},{2,1},{3,2,1},{4,3,2}};
    auto table=[&]{return standings(f,field).value();};
    if (n=="rank_equal") {
        CHECK(!table().winner && table().total==4000000 && table().share(1)==.5 && table().share(2)==.5);
    } else if (n=="rank_exact" || n=="rank_low" || n=="rank_high" || n=="rank_round") {
        f[0].capacity.kg=1040.+(n=="rank_high" ? .001 : n=="rank_exact" ? 0 : -.001);
        f[1].capacity.kg=960;
        const auto t=table();
        if (n=="rank_round") CHECK(std::llround(t.share(1)*100)==51 && !t.winner);
        else CHECK(t.winner==(n=="rank_low" ? 0u : 1u));
    } else if (n=="rank_enemy") {
        f[3].capacity.kg=1100;
        CHECK(table().winner==2 && !table().share(4) && table().leaders[1].vehicles==2);
    } else if (n=="rank_swap") {
        field[2].employer=2;
        CHECK(table().share(2)==.75 && table().leaders.front().vehicles==1);
    } else if (n=="rank_join") {
        field[0].logo=4;
        const auto t=table();
        CHECK(t.leaders.size()==2 && t.leaders.front().logo==4 && !t.share(3) && !t.share(99));
    } else if (n=="rank_price" || n=="rank_volume") {
        if (n=="rank_price") f[3].price=999999;
        else f[3].capacity.m3=.001;
        CHECK(table().share(2)==.5 && table().total==4000000);
    } else if (n=="rank_empty") {
        field.clear(); CHECK(!table().total && !table().winner && !table().share(1));
    } else if (n=="rank_zero") {
        for (auto& v:f) v.capacity.kg=0;
        CHECK(!table().winner && !table().total && table().leaders.size()==2);
    } else if (n=="rank_tractor") {
        f[0].kind=VehicleKind::tractor; f[0].trailers={5}; f[5].kind=VehicleKind::semitrailer;
        f[5].capacity.kg=9999; f[0].capacity.kg=2100;
        CHECK(table().total==5100000 && table().winner==1);
    } else if (n=="rank_same") {
        field[0].variant=field[3].variant;
        CHECK(table().total==4000000 && table().leaders[0].vehicles==2);
    } else if (n=="rank_parked") {
        field[0].occupied=field[2].occupied=true;
        CHECK(table().total==4000000 && table().share(1)==.5);
    } else if (n=="rank_reverse") {
        std::reverse(field.begin(),field.end()); CHECK(table().share(1)==.5 && table().leaders.front().id==2);
    } else if (n=="rank_full") {
        field.clear();
        for (unsigned i=1;i<=4096;++i) field.push_back({i,0,i==1 ? 0u : 1u});
        f[0].capacity.kg=1e6;
        CHECK(table().total==4096000000000ull && table().winner==1);
        field.push_back({4097,0}); CHECK(!standings(f,field));
    } else if (n=="rank_fee" || n=="rank_fee_full" || n=="rank_fee_zero" || n=="rank_fee_real") {
        f[0].price=32000;
        if (n=="rank_fee_real") {
            field={{1,0},{2,1}}; f[0].capacity.kg=8000; f[1].capacity.kg=566640;
            CHECK(table().advance(f[0])==329902200);
        } else {
            if (n=="rank_fee_full") field={{1,0}};
            if (n=="rank_fee_zero") field={{2,0}};
            CHECK(table().advance(f[0])==(n=="rank_fee" ? 937500000 : n=="rank_fee_full" ? 1562500000 : 312500000));
        }
    } else if (n=="rank_bad_fee") {
        f[5].kind=VehicleKind::semitrailer; CHECK(!table().advance(f[5]));
        f[5].kind=VehicleKind::car; f[5].price=0; CHECK(!table().advance(f[5]));
    } else {
        if (n=="rank_duplicate") field[1].id=1;
        else if (n=="rank_id") field[2].id=0;
        else if (n=="rank_variant") field[0].variant=6;
        else if (n=="rank_index") f[0].id=1;
        else if (n=="rank_orphan") field[2].employer=99;
        else if (n=="rank_cycle") field[1].employer=4;
        else if (n=="rank_nested") field[2].employer=4;
        else if (n=="rank_nan") f[1].capacity.kg=std::numeric_limits<double>::quiet_NaN();
        else if (n=="rank_negative") f[1].capacity.kg=-1;
        else if (n=="rank_semi") f[1].kind=VehicleKind::semitrailer;
        else if (n=="rank_dealer") f[1].trucker=false;
        else return false;
        CHECK(!standings(f,field));
    }
    return true;
}
bool pools(Name n) {
    if (n.substr(0,5)!="pool_") return false;
    auto f=fleet(10);
    auto p=drivers(f);
    std::vector<VehicleSpec> cars{service_stand::truck()};
    auto grid=[&]{return select_carriers(cars,f,p,item,{1000,2500},42);};
    if (n=="pool_order") {
        CHECK(p.size()==10 && p[4].variant==8 && p[5].variant==1 && p.back().id==11);
    } else if (n=="pool_roles") {
        f[0].mafia=true; f[2].trucker=false; f[4].police=true; f[5].kind=VehicleKind::semitrailer;
        auto others=drivers(f);
        CHECK(others.size()==6 && others.front().variant==6);
    } else if (n=="pool_large") {
        auto many=drivers(fleet(158)); CHECK(many.size()==50 && many.back().variant==98 && many.front().id==2);
    } else if (n=="pool_tractor") {
        f[2].kind=VehicleKind::tractor; p.resize(2);
        CHECK(grid().size()==1 && grid()[0].variant==0u);
    } else if (n=="pool_empty") {
        for (auto& c:p) c.occupied=true;
        CHECK(grid().empty());
    } else if (n=="pool_fuel") {
        auto fuel=item; fuel.fuel=true;
        CHECK(select_carriers(cars,f,p,fuel,{1000,2500},1).empty());
    } else if (n=="pool_player") {
        p.resize(2); p[0].id=1;
        CHECK(grid().size()==1 && grid().front().carrier==3);
    } else if (n=="pool_last" || n=="pool_first" || n=="pool_block" || n=="pool_other") {
        p.resize(n=="pool_first" ? 6 : 4); p[1].employer=1;
        if (n=="pool_block") p[1].occupied=true;
        if (n=="pool_other") { p[0].employer=2; p[2].employer=1; p[3].employer=1; }
        auto g=grid();
        if (n=="pool_last") CHECK(g.size()==4 && g.back().carrier==3);
        if (n=="pool_first" || n=="pool_block") {
            CHECK(g.size()==(n=="pool_first" ? 5u : 3u));
            for (const auto& entry:g) CHECK(entry.carrier!=3);
        }
        if (n=="pool_other") CHECK(g.front().carrier==2);
    } else if (n=="pool_worker" || n=="pool_available") {
        auto c=accounts();
        p=drivers(f,&c,nullptr,n=="pool_worker" ? 2 : 0);
        CHECK(p.size()==10 && p[5].employer==1 && p[5].account==2 && p[5].occupied==(n=="pool_worker"));
    } else if (n=="pool_park" || n=="pool_expired" || n=="pool_sale" || n=="pool_release") {
        auto m=Market::place(sites(),f,42,{{30,0,10},{31,2,0}}).value();
        if (n=="pool_release") CHECK(m.release({30,0,10},10));
        if (n=="pool_expired") CHECK(!m.stands()[0].available(10) && !m.release({30,0,10},9));
        p=drivers(f,nullptr,&m); p.resize(2);
        CHECK(!p[1].occupied && p[0].occupied==(n!="pool_release"));
        if (n=="pool_sale") CHECK(grid().size()==1 && grid().front().variant==2u);
        else CHECK(grid().size()==(n=="pool_release" ? 2u : 1u));
    } else if (n=="pool_twin" || n=="pool_identity" || n=="pool_human" || n=="pool_missing") {
        p.resize(2); p[1].variant=p[0].variant;
        auto g=grid();
        CHECK(g.size()==2 && g[0].carrier!=g[1].carrier && g[0].variant==g[1].variant);
        if (n=="pool_twin") {
            auto d=job(cars[0],capital,0,item,&g);
            const auto& r=d.race()->drivers();
            CHECK(r.size()==2 && r[0].carrier==g[0].carrier && r[1].carrier==g[1].carrier);
        } else {
            auto d=job(cars[0],capital,0,item);
            if (n=="pool_identity") g[0].carrier=g[1].carrier;
            if (n=="pool_human") g[0].carrier=1;
            if (n=="pool_missing") g[0].variant.reset();
            Race r;
            CHECK(!r.prepare(d.route(),item,d.shipment(),{},g,{},d.deadline()));
        }
    } else if (n=="pool_fill" || n=="pool_vacancies" || n=="pool_staff" || n=="pool_independent") {
        auto many=fleet(50);
        auto m=Market::create(sites(),many,21,0,{0,0,0,20},{2,4,8}).value();
        if (n=="pool_fill") {
            CHECK(m.stands().size()==20);
            std::set<unsigned> ids;
            for (const auto& s:m.stands()) CHECK(ids.insert(s.variant).second);
        } else if (n=="pool_vacancies") {
            CHECK(!Market::create(sites(),f,42,0,{0,0,0,11}));
        } else if (n=="pool_staff") {
            for (const auto& s:m.stands()) CHECK(s.variant!=2 && s.variant!=4 && s.variant!=8);
        } else {
            auto world=drivers(many,nullptr,&m);
            CHECK(std::count_if(world.begin(),world.end(),[](auto& c){return c.occupied;})==20);
            for (const auto& e:select_carriers(cars,many,world,item,{1000,2500},42))
                for (const auto& s:m.stands()) CHECK(s.variant!=e.variant);
        }
    } else return false;
    return true;
}

bool records(Name n) {
    if (n.substr(0,5)!="save_") return false;
    auto f=fleet(3);
    auto game=Employment::start(f[0],capital).value();
    if (n=="save_rival") {
        f[1].capacity.kg=10000;
        CHECK(game.update_standings(f)==4 && game.champion()==4);
        const auto data=game.save({});
        auto again=std::get<Employment>(Employment::load({data.data(),data.size()},{},f));
        CHECK(again.champion()==4 && !again.update_standings(f));
        return true;
    }
    if (n=="save_market") CHECK(game.populate(sites(),f,42,{1,0,0,1}));
    earn(game);
    CHECK(!game.update_standings(f) && game.table(f)->share(1)==.25);
    CHECK(game.invite(2,{f[1],fee}) && game.hire(2)==HireStatus::hired);
    CHECK(game.table(f)->share(1)==.5 && !game.update_standings(f));
    if (n=="save_trade") {
        auto replacement=f[1]; replacement.id=3; replacement.capacity.kg=9000;
        f.push_back(replacement);
        DealerCatalog catalog{{},{{0},{3}}};
        CHECK(game.deal(catalog,f,{Deal::trade,3})==DealStatus::bought);
        CHECK(game.table(f)->total==21000000 && game.table(f)->share(1)<.5);
        return true;
    }
    earn(game);
    CHECK(game.invite(3,{f[2],fee}) && game.hire(3)==HireStatus::hired);
    CHECK(game.table(f)->total==4000000 && game.table(f)->share(1)==.75);
    CHECK(game.update_standings(f)==1 && game.champion()==1 && !game.update_standings(f));
    auto data=game.save({});
    CHECK(data[4]==9);
    auto load=[&]{return Employment::load({data.data(),data.size()},{},f,sites());};
    auto next=std::get<Employment>(load());
    CHECK(next.save({})==data && next.champion()==1 && !next.update_standings(f));
    if (n=="save_exact") {
        CHECK(next.consecutive_wins()==2 && owner(next).cash==owner(game).cash);
    } else if (n=="save_market") {
        CHECK(next.market() && next.market()->stands().size()==game.market()->stands().size());
    } else if (n=="save_decline") {
        CHECK(next.dismiss(2,false).status==ReleaseStatus::declined && next.save({})==data);
    } else if (n=="save_last" || n=="save_dismiss" || n=="save_no_repeat" || n=="save_growth") {
        CHECK(next.dismiss(2).returned==asset && owner(next).logo);
        CHECK(next.dismiss(3).returned==asset && !owner(next).logo);
        data=next.save({});
        auto again=std::get<Employment>(load());
        CHECK(again.table(f)->share(1)==.25 && again.champion()==1);
        if (n=="save_last") CHECK(!again.roster().employees(1) && !again.roster().find(2)->employer);
        if (n=="save_dismiss") CHECK(again.dismiss(3).status==ReleaseStatus::inactive && again.save({})==data);
        if (n=="save_no_repeat") CHECK(!again.update_standings(f) && owner(again).cash==owner(game).cash+2*asset);
        if (n=="save_growth") {
            earn(again);
            CHECK(again.hire(2)==HireStatus::hired && again.hire(3)==HireStatus::hired);
            CHECK(again.table(f)->winner==1 && !again.update_standings(f));
        }
    } else {
        const auto put=[&](std::size_t p,std::uint32_t x) {
            for (unsigned i=0;i<4;++i,x>>=8) data[p+i]=static_cast<std::uint8_t>(x);
        };
        if (n=="save_recursive") put(12,9);
        else if (n=="save_zero") put(16,0);
        else if (n=="save_unknown") put(16,5);
        else if (n=="save_range") put(16,52);
        else if (n=="save_legacy") put(12,1);
        else if (n=="save_crc") data[16]^=2;
        else return false;
        if (n!="save_crc") put(data.size()-4,session::detail::checksum({data.data(),data.size()-4}));
        CHECK(std::holds_alternative<base::Diagnostic>(load()));
    }
    return true;
}

bool check(Name n) { return ratings(n) || settlements(n) || pools(n) || records(n); }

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
    auto e=Employment::start(f.at(64),capital).value();
    auto t=e.table(f).value();
    auto pool=drivers(f);
    CHECK(pool.size()==50 && t.leaders.size()==51);
    pool.insert(pool.begin(),Carrier{1,e.garage()->owned.id});
    for (const auto& actor:pool) {
        const auto& v=f.at(actor.variant);
        const auto& row=t.leaders.at(actor.id-1);
        CHECK(row.id==actor.id);
        std::cout<<"r "<<row.id<<' '<<v.id<<' '<<v.slot<<' '<<row.grams<<' '
                 <<std::llround(t.share(row.id)*1e12)<<' '<<t.advance(v).value()<<'\n';
    }
    const auto places=assets::parking_sites(c);
    for (unsigned seed=1;seed<=128;++seed) {
        auto m=Market::create(places,f,seed,0).value();
        auto world=drivers(f,nullptr,&m);
        auto grid=select_carriers(c.vehicles,f,world,*product,{1000,2500},seed);
        CHECK(grid.size()==5 && m.stands().size()==55);
        std::cout<<"p "<<seed;
        for (const auto& s:m.stands()) if (s.hire_until) std::cout<<' '<<s.variant;
        for (const auto& a:grid) std::cout<<' '<<a.carrier<<' '<<a.variant.value();
        std::cout<<'\n';
    }
    // A real delivery earns the licence. No edits to a serialized balance or contract.
    CHECK(e.populate(places,f,42));
    earn(e,c.vehicles.at(21),*product);
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    auto data=e.save(inputs);
    CHECK(valid_company_file({data.data(),data.size()}) && owner(e).licences.count()==1);
    std::ofstream out(std::filesystem::u8path(dest),std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
    out.close();
    CHECK(out);
    std::cout<<"b "<<e.now()<<' '<<owner(e).cash<<' '<<owner(e).licences.count()<<'\n';
    // Travel and spend real licences until the first time the threshold is reached.
    auto career=Employment::start(f.at(64),5*capital).value();
    unsigned won=0;
    for (unsigned i=1;i<pool.size();++i) {
        if (!owner(career).licences.count()) earn(career,c.vehicles.at(21),*product);
        auto& v=f[pool[i].variant];
        const auto advance=career.table(f)->advance(v).value();
        CHECK(career.invite(i+1,{v,advance}));
        const auto hire=career.hire(i+1);
        if (hire==HireStatus::funds) break;
        CHECK(hire==HireStatus::hired);
        const auto stage=career.table(f).value();
        const auto event=career.update_standings(f);
        if (event) ++won;
        std::cout<<"w "<<i<<' '<<stage.leaders[0].grams<<' '<<stage.total<<' '<<advance<<' '
                 <<owner(career).cash<<' '<<career.now()<<' '<<career.consecutive_wins()<<' '
                 <<event<<' '<<career.champion()<<'\n';
        auto file=career.save(inputs);
        career=std::get<Employment>(Employment::load({file.data(),file.size()},inputs,f,places));
        CHECK(career.save(inputs)==file && !career.update_standings(f));
        if (won && i>35) break;
    }
    CHECK(won==1);
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==6 && Name{argv[1]}=="--fleet") return survey(argv[2],argv[3],argv[4],argv[5]);
    return atomic_main(argc,argv,check);
}
