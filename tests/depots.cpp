#include "service_stand.hpp"
#include <reht2/formats/supply.hpp>
#include <reht2/sim/depot.hpp>
#include <algorithm>
#include <set>
#include <iostream>
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/depot.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/session/delivery.hpp>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using Name=std::string_view;
using R=DepotResult;
using Tick=DepotBoard::Tick;
constexpr auto truck=Body::truck,car=Body::car;
constexpr Tick period=DepotBoard::period;
constexpr Location origin{10,0,3};
Location receiver(unsigned town) { return {100.*town,0,3}; }

std::vector<Product> goods() {
    return {{"ORE",0,truck,10,.001,100,.8,.75},
            {"BOX",1,truck,.1,1,25,.5,.5},
            {"MAIL",2,car,1,.1,25,.5,.5},
            {"HIDDEN",3,truck,5,.05,30,.4,.5,false,true},
            {"FUEL",4,truck,1,.001,1,.4,.25,true}};
}
Supply stock() {
    Supply supply;
    for (auto& town:supply) town={0,2};
    supply[1]={1,2};
    return supply;
}
DepotMap layout() {
    DepotMap map;
    for (unsigned i=0;i<freight_towns;++i) {
        for (unsigned j=0;j<=4;++j) {
            for (unsigned k=0;k<freight_towns;++k)
                map.metres[i][j][k]=500.+1000*i+50*j+100*k;
            auto p=receiver(i);
            p[0]+=10*j;
            map.sites.push_back({17,100*i+j,{p,0,1,3,2},0,true});
        }
    }
    map.sites.push_back({19,0,{{0,10,3}},5,false});
    map.sites.push_back({17,1201,{{-10,0,3}},4,false});
    return map;
}
DepotBoard fresh(unsigned seed=42,unsigned progress=0) {
    auto b=DepotBoard::create(goods(),stock(),seed,progress);
    CHECK(b);
    return std::move(*b);
}
bool equal(const DepotBoard& a,const DepotBoard& b) {
    if (a.revisions()!=b.revisions()) return false;
    for (unsigned i=0;i<posting_count;++i) {
        const auto& x=a.postings()[i];
        const auto& y=b.postings()[i];
        if (!x || !y || x->due!=y->due || x->ticket!=y->ticket || x->target!=y->target ||
            x->goods.id!=y->goods.id || x->goods.declared!=y->goods.declared) return false;
    }
    return true;
}
bool table(Name n) {
    std::vector<std::uint8_t> data;
    const auto put=[&](unsigned value) {
        for (unsigned i=0;i<4;++i) data.push_back(static_cast<std::uint8_t>(value>>(i*8)));
    };
    put(0x4f544852); put(1); put(2); put(7); put(1);
    put(2); put(0); put(1);
    for (unsigned i=1;i<11;++i) put(0);
    const auto parse=[&](std::size_t size){return formats::supply_table("test",{data.data(),size});};
    if (n=="stock_read") {
        const auto t=std::get<formats::SupplyTable>(parse(data.size()));
        CHECK(t.count==2 && t.catalogue==4294967303ull && t.stock[0].at(1)==1 && t.stock[10].empty());
        return true;
    }
    if (n=="stock_truncate") {
        for (std::size_t i=0;i<data.size();++i) CHECK(parse(i).index()==1);
        return true;
    }
    if (n=="stock_magic") data[0]=0;
    else if (n=="stock_version") data[4]=2;
    else if (n=="stock_count") data[8]=0;
    else if (n=="stock_bound") data[10]=1;
    else if (n=="stock_per_town") data[20]=3;
    else if (n=="stock_duplicate") data[28]=0;
    else if (n=="stock_item") data[28]=2;
    else if (n=="stock_tail") data.push_back(1);
    else if (n=="stock_size") data.resize(formats::supply_limit+1);
    else return false;
    CHECK(parse(data.size()).index()==1);
    return true;
}
bool run(Name n) {
    if (n.substr(0,6)=="stock_") return table(n);
    auto g=goods();
    auto s=stock();
    auto b=fresh();
    auto map=layout();
    auto v=service_stand::truck();
    v.slot=21;
    const auto p=*b.lookup(1,truck);
    const auto turn=((p.due+period-1)/period)*period;
    const auto ticket=[&](unsigned code){return b.lookup(code,truck)->ticket;};
    const auto load=[&](unsigned code){return b.take(map,v,code,ticket(code)).result;};
    if (n=="empty_catalogue") CHECK(!DepotBoard::create({},s,1));
    else if (n=="bad_id") { g[1].id=2; CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="bad_name") { g[1].key.clear(); CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="bad_body") { g[1].body=Body::none; CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="pre_disguised") { g[3].declared="ORE"; CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="bad_progress") CHECK(!DepotBoard::create(g,s,1,1000001));
    else if (n=="used_twice") { s[0].push_back(0); CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="fuel_in_town") { s[0].push_back(4); CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="illegal_in_town") { s[0].push_back(3); CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="bad_index") { s[1].push_back(5); CHECK(!DepotBoard::create(g,s,1)); }
    else if (n=="empty_board") {
        g.pop_back();
        b=*DepotBoard::create(g,{},1);
        CHECK(b.advance(86400*hz) && !b.revisions() && b.list(1,truck).empty());
    } else if (n=="single_column") {
        s[2]={2};
        b=*DepotBoard::create(g,s,0);
        CHECK(!b.lookup(201,truck) && b.lookup(201,car) && b.revisions()==92);
    } else if (n=="address") CHECK(depot_code(1)=="0001" && depot_code(1101)=="1101" && depot_code(10000).empty());
    else if (n=="indexed") {
        unsigned i=0;
        for (const auto& row:b.postings()) {
            CHECK(row && row->ticket==++i && b.lookup(row->code,row->column)==&*row);
        }
        CHECK(i==96 && b.revisions()==96);
    } else if (n=="bad_gate") {
        for (auto c:{0u,5u,100u,1099u,1102u,1501u,~0u}) CHECK(!b.lookup(c,truck));
    } else if (n=="no_body") CHECK(!b.lookup(1,Body::none) && b.list(0,Body::none).empty());
    else if (n=="no_self") {
        for (const auto& r:b.postings()) if (r->code<1100) CHECK(r->target<11 && r->target!=r->code/100);
    } else if (n=="group") {
        for (const auto& r:b.postings()) if (r->code<1100)
            CHECK(r->goods.id==(r->column==car ? 2u : r->code/100==1 ? 1u : 0u));
    } else if (n=="oil") {
        for (const auto& r:b.postings()) if (r->code>=1100)
            CHECK(r->goods.fuel && r->target>=15 && r->target<29 && r->code%100==1);
    } else if (n=="lifetimes") {
        for (unsigned i=0;i<20;++i) {
            CHECK(b.advance(i*500*hz));
            for (const auto& r:b.postings()) {
                const auto dt=r->due-r->issued;
                CHECK(dt>=200*hz && dt<=499*hz && dt%hz==0 && r->issued%period==0);
            }
        }
    } else if (n=="seed") CHECK(equal(b,fresh()) && !equal(b,fresh(0)));
    else if (n=="item_weight") {
        for (auto& t:s) t={0,1};
        b=*DepotBoard::create(g,s,42);
        unsigned same=0;
        for (unsigned t=0;t<1100;t+=100)
            same+=b.lookup(t+1,truck)->goods.id==b.lookup(t+2,truck)->goods.id;
        CHECK(same<5);
    } else if (n=="destination_weight") {
        for (unsigned t=0;t<11;++t) {
            std::set<unsigned> targets;
            for (auto c:{car,truck}) for (unsigned j=1;j<=4;++j) targets.insert(b.lookup(t*100+j,c)->target);
            CHECK(targets.size()>=7);
        }
    } else if (n=="list_local") {
        for (unsigned i=0;i<11;++i) for (auto c:{car,truck}) {
            const auto rows=b.list(i,c);
            CHECK(rows.size()>=4 && rows.size()<=8);
            for (unsigned j=0;j<4;++j) CHECK(rows[j].code==100*i+j+1 && rows[j].column==c);
        }
    } else if (n=="list_remote") {
        auto rows=b.list(3,truck);
        std::set<unsigned> codes;
        CHECK(rows.size()>4);
        for (unsigned i=4;i<rows.size();++i)
            CHECK(rows[i].code/100!=3 && codes.insert(rows[i].code).second &&
                  rows[i].ticket==ticket(rows[i].code));
    } else if (n=="list_invalid") CHECK(b.list(11,car).empty() && b.list(~0u,truck).empty());
    else if (n=="list_stable") {
        auto a=b.list(0,car);
        CHECK(b.advance(199*hz));
        auto d=b.list(0,car);
        CHECK(a.size()==d.size());
        for (unsigned j=0;j<a.size();++j) CHECK(a[j].ticket==d[j].ticket);
    } else if (n=="list_renew") {
        CHECK(b.advance(5000*hz-1));
        auto a=b.list(0,truck);
        CHECK(b.advance(5000*hz));
        auto d=b.list(0,truck);
        CHECK(a.size()>4 && d.size()>4 && a[4].code!=d[4].code);
    } else if (n=="list_no_rng") {
        auto a=fresh();
        for (unsigned j=0;j<11;++j) { b.list(j,truck); b.preview(map,v,100*j+1); }
        CHECK(a.advance(600*hz) && b.advance(600*hz) && equal(a,b));
    } else if (n=="reverse_clock") CHECK(b.advance(10) && !b.advance(9) && b.now()==10);
    else if (n=="huge_clock") CHECK(!b.advance(7ull*86400*hz+1) && !b.now() && equal(b,fresh()));
    else if (n=="clock_step") {
        auto a=fresh();
        for (unsigned t=0;t<100000;t+=137) CHECK(a.advance(t));
        CHECK(b.advance(a.now()) && equal(a,b));
    } else if (n=="clock_repeat") {
        CHECK(b.advance(turn));
        auto a=b;
        CHECK(b.advance(turn) && equal(a,b));
    }
    else if (n=="left") CHECK(p.left(0)==p.due && p.left(p.due-1)==1 && !p.left(p.due) && !p.left(p.due+1));
    else if (n=="before_due") CHECK(b.advance(p.due-1) && load(1)==R::loaded && b.cargo()[0].post.ticket==p.ticket);
    else if (n=="at_due") CHECK(p.due<turn && b.advance(p.due) && b.take(map,v,1,p.ticket).result==R::loaded);
    else if (n=="before_turn") CHECK(b.advance(turn-1) && b.take(map,v,1,p.ticket).result==R::loaded);
    else if (n=="turn") CHECK(b.advance(turn) && ticket(1)!=p.ticket && b.lookup(1,truck)->issued==turn);
    else if (n=="after_turn") CHECK(b.advance(turn+1) && b.take(map,v,1,p.ticket).result==R::stale && b.cargo().empty());
    else if (n=="exact_deadline") {
        for (const auto& row:b.postings()) if (row->due%period==0) {
            auto old=*row;
            CHECK(b.advance(old.due) && b.lookup(old.code,old.column)->ticket!=old.ticket);
            return true;
        }
        return false;
    } else if (n=="quiet") {
        CHECK(b.advance(turn-1) && load(2)==R::loaded);
        CHECK(b.advance(turn+period) && ticket(1)==p.ticket);
        CHECK(b.advance(turn+2*period) && ticket(1)!=p.ticket);
    } else if (n=="quiet_exact") {
        CHECK(b.advance(turn-2*period) && load(2)==R::loaded);
        CHECK(b.advance(turn) && ticket(1)!=p.ticket);
    } else if (n=="quiet_rejected") {
        CHECK(b.advance(turn-1) && b.take(map,v,1,0).result==R::stale);
        CHECK(b.advance(turn) && ticket(1)!=p.ticket);
    } else if (n=="quiet_full") {
        CHECK(load(1)==R::loaded && b.advance(turn-1) && load(2)==R::full);
        CHECK(b.advance(turn) && ticket(1)==p.ticket);
    } else if (n=="quiet_unload") {
        CHECK(load(1)==R::loaded && b.advance(turn-1) && b.unload_at(map,receiver(p.target))==1);
        CHECK(b.advance(turn) && ticket(1)==p.ticket);
    } else if (n=="wrong_column") CHECK(b.take(map,v,1,b.lookup(1,car)->ticket).result==R::stale);
    else if (n=="wrong_ticket") CHECK(b.take(map,v,1,ticket(2)).result==R::stale && b.cargo().empty());
    else if (n=="gate_missing") CHECK(b.take(map,v,0,0).result==R::missing);
    else if (n=="trailer") { v.trailer_type_raw=1; CHECK(load(1)==R::wrong_vehicle); }
    else if (n=="tanker") CHECK(load(1101)==R::tanker && !b.preview(map,v,1101));
    else if (n=="unreachable") {
        map.metres[0][1][p.target]=0;
        CHECK(load(1)==R::unreachable && !b.preview(map,v,1));
    } else if (n=="town_gap") {
        map.metres[0][0][p.target]=0;
        CHECK(!map.leg(1,p.target) && load(1)==R::unreachable);
    } else if (n=="leg_out") CHECK(!map.leg(100,0) && !map.leg(1101,0) && !map.leg(1,0) && !map.leg(1,11));
    else if (n=="rate") {
        auto a=b.preview(map,v,1);
        map.metres[0][1][p.target]+=100;
        auto d=b.preview(map,v,1);
        CHECK(a && d && a->terms.seconds==d->terms.seconds && std::abs(d->terms.lot.rate-a->terms.lot.rate-34.5)<1e-8);
    } else if (n=="allowance") {
        auto a=b.preview(map,v,1);
        map.metres[0][0][p.target]+=100;
        auto d=b.preview(map,v,1);
        CHECK(a && d && a->terms.seconds+10==d->terms.seconds && d->terms.lot.rate==a->terms.lot.rate);
    } else if (n=="car") {
        v.body=car;
        auto id=b.lookup(1,car)->ticket;
        CHECK(b.take(map,v,1,id).result==R::loaded && b.cargo()[0].post.goods.id==2);
    } else if (n=="capacity") { v.capacity={}; CHECK(!b.preview(map,v,1)); }
    else if (n=="progress_edge") CHECK(equal(b,fresh(42,250000)));
    else if (n=="risk" || n=="scanner" || n=="declaration") {
        b=fresh(42,250001);
        CHECK(b.advance(hz));
        for (const auto& r:b.postings()) if (r->goods.disguised()) {
            const auto code=r->code;
            const auto d=b.preview(map,v,code);
            const auto a=b.preview(map,v,code,true);
            CHECK(a && d && r->column==truck);
            if (n=="risk") CHECK(a->post.goods.id==3 && !a->post.goods.declared.empty());
            if (n=="scanner") {
                CHECK(a->display==3 && b.advance(2*hz));
                CHECK(b.preview(map,v,code,true)->display==d->display);
            }
            if (n=="declaration") CHECK(d->display==r->goods.declared_id && d->terms.lot.rate==a->terms.lot.rate);
            return true;
        }
        return false;
    } else if (n=="box") CHECK(depot_at(map,{12,3,5})->code==1 && !depot_at(map,{12.01,3,5}));
    else if (n=="height") CHECK(!depot_at(map,{10,0,5.01}) && !depot_at(map,{10,0,.99}));
    else if (n=="sphere") CHECK(depot_at(map,{0,13,7})->action==19 && !depot_at(map,{0,13,7.01}));
    else if (n=="bad_pose") CHECK(!depot_at(map,{0,10,std::numeric_limits<double>::quiet_NaN()}));
    else if (n=="nearest") {
        map.sites.push_back({19,9,{{10,0,4}},2,false});
        CHECK(depot_at(map,origin)->code==1 && depot_at(map,{10,0,3.8})->code==9);
    } else if (n=="physical_gate") CHECK(b.take_at(map,origin,v,1,p.ticket).result==R::loaded);
    else if (n=="outside") CHECK(b.take_at(map,{13,0,3},v,1,p.ticket).result==R::wrong_gate);
    else if (n=="info") CHECK(b.take_at(map,{0,10,3},v,0,0).result==R::wrong_gate);
    else if (n=="remote") CHECK(b.take_at(map,origin,v,2,ticket(2)).result==R::wrong_gate);
    else if (n=="orphan") CHECK(b.take_at(map,{-10,0,3},v,1201,ticket(1201)).result==R::wrong_gate);
    else if (n=="keep_visible") CHECK(load(1)==R::loaded && ticket(1)==p.ticket && b.preview(map,v,1));
    else if (n=="duplicate") CHECK(load(1)==R::loaded && load(1)==R::busy && b.cargo().size()==1);
    else if (n=="mass_full") CHECK(load(1)==R::loaded && load(2)==R::full && b.cargo().size()==1);
    else if (n=="volume_full") CHECK(load(101)==R::loaded && load(102)==R::full && b.cargo().size()==1);
    else if (n=="second_lot") {
        CHECK(load(1)==R::loaded && load(101)==R::loaded && b.cargo().size()==2);
        CHECK(b.cargo()[0].terms.lot.kg==850 && b.cargo()[1].terms.lot.m3==8.5);
    } else if (n=="reverse_load") CHECK(load(101)==R::loaded && load(1)==R::loaded && load(102)==R::full);
    else if (n=="different_truck") {
        CHECK(load(1)==R::loaded);
        ++v.slot;
        CHECK(load(101)==R::wrong_vehicle && b.cargo().size()==1);
    } else if (n=="fixed_terms") {
        CHECK(load(1)==R::loaded && b.advance(turn));
        CHECK(b.cargo()[0].post.ticket==p.ticket && ticket(1)!=p.ticket);
    } else if (n=="wrong_receiver") {
        CHECK(load(1)==R::loaded && !b.unload_at(map,receiver(0)) && !b.unload_at(map,origin) && !b.unload_at(map,{0,10,3}));
        CHECK(b.cargo().size()==1);
    } else if (n=="partial_drop" || n=="reverse_drop") {
        unsigned second=101;
        while (second<=104 && b.lookup(second,truck)->target==p.target) ++second;
        CHECK(second<=104 && load(1)==R::loaded && load(second)==R::loaded);
        auto q=b.lookup(second,truck)->target;
        if (n=="reverse_drop") {
            CHECK(b.unload_at(map,receiver(q))==1 && b.cargo().front().post.target==p.target);
            CHECK(b.unload_at(map,receiver(p.target))==1);
        } else {
            CHECK(b.unload_at(map,receiver(p.target))==1 && b.cargo().front().post.target==q);
            CHECK(b.unload_at(map,receiver(q))==1);
        }
        CHECK(b.cargo().empty());
    } else if (n=="joint_drop") {
        for (unsigned i=0;i<11;++i) for (unsigned gate=1;gate<=4;++gate) for (unsigned k=101;k<=104;++k) {
            if (i==1) continue;
            const unsigned j=i*100+gate;
            auto to=b.lookup(j,truck)->target;
            if (to!=b.lookup(k,truck)->target) continue;
            CHECK(load(j)==R::loaded && load(k)==R::loaded && b.unload_at(map,receiver(to))==2);
            return b.cargo().empty();
        }
        return false;
    } else if (n=="driveway" || n=="bad_driveway" || n=="wrong_floor" || n=="yard_price" || n=="yard_repeat") {
        Itinerary route;
        route.from="0001"; route.to="0100";
        route.marks={{{14,0,3},0},{{96,0,3},82000}};
        route.metres=82;
        route.pricing=FreightDistances{175,220};
        route.legs={{"test",82000,false}};
        if (n=="bad_driveway" || n=="wrong_floor") {
            if (n=="bad_driveway") route.marks.back().xyz[0]=88;
            else route.marks.back().xyz[2]=6;
            CHECK(!connect_depots(route,map) && !route.receiver && route.marks.size()==2);
            return true;
        }
        CHECK(connect_depots(route,map));
        if (n=="yard_price") CHECK(route.pricing->load_m==175 && route.pricing->town_m==220);
        if (n=="yard_repeat") CHECK(connect_depots(route,map));
        CHECK(route.marks.size()==4 && route.legs.size()==3 && route.length()==90000 && route.metres==90);
        CHECK(route.marks.front().xyz==origin && route.marks.back().xyz==receiver(1));
        CHECK(route.legs[0].end_mm==4000 && route.legs[1].end_mm==86000 && route.legs[2].end_mm==90000);
    } else if (n=="drop_once") {
        CHECK(load(1)==R::loaded && b.unload_at(map,receiver(p.target))==1);
        CHECK(!b.unload_at(map,receiver(p.target)));
    } else return false;
    return true;
}

// The same 100 m lane isolates cargo handling from road choice. The receiver
// can be reached with ordinary drive inputs, without editing a saved position.
session::Delivery shipment(const VehicleSpec& v,const Product& p) {
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{p.label(),v.slot,0,1000000000,1000000,0,0,p};
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{100,0,0},100000}};
    r.legs={{"lane",100000,false}};
    r.pricing=FreightDistances{100,900};
    r.receiver=ReceivingArea{{100,0,0},1,0,7.5,2,2,200};
    auto result=session::Delivery::create(o,std::move(r),v);
    CHECK(result.index()==0);
    return std::get<session::Delivery>(std::move(result));
}

int routes(const char* root) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto catalog=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto map=std::get<DepotMap>(assets::depot_map(dir,catalog));
    auto item=goods().front();
    auto v=catalog.vehicles.at(21);
    for (unsigned i=0;i<11;++i) for (unsigned j=1;j<=4;++j) for (unsigned k=0;k<11;++k) if (k!=i) {
        const auto gate=100*i+j;
        const auto cost=map.leg(gate,k);
        Order o;
        o.from=depot_code(gate);
        o.to=depot_code(100*k);
        o.bill=Waybill{item.label(),v.slot,0,1000000000,1000000,0,0,item};
        auto route=std::get<Itinerary>(assets::plan(catalog,o,0));
        CHECK(cost && route.pricing && std::abs(route.pricing->load_m-cost->load_m)<1e-6);
        CHECK(std::abs(route.pricing->town_m-cost->town_m)<1e-6);
        const auto way=route.length();
        CHECK(connect_depots(route,map));
        const auto start=depot_at(map,route.marks.front().xyz);
        const auto end=depot_at(map,route.marks.back().xyz);
        CHECK(start && start->code==gate && end && end->code==100*k);
        auto result=session::Delivery::create(o,route,v);
        CHECK(result.index()==0);
        auto& run=std::get<session::Delivery>(result);
        run.step(DepotAction::load);
        CHECK(run.state().cargo>0 && !run.finished());
        std::cout<<gate<<' '<<k<<' '<<std::llround(1000*route.pricing->load_m)<<' '
                 <<std::llround(1000*route.pricing->town_m)<<' '<<route.length()-way<<'\n';
    }
    return 0;
}

int scan(const char* root,const char* path) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto vehicles=std::get<assets::Catalog>(assets::load_catalog(dir)).vehicles;
    const auto bytes=adapters::read_file(std::filesystem::u8path(path),formats::goods_limit);
    auto items=std::get<std::vector<Product>>(assets::load_goods(path,{bytes.data(),bytes.size()}));
    for (auto item:items) {
        if (item.illegal) {
            for (const auto& cover:items) if (!cover.illegal && !cover.fuel && cover.body==item.body) {
                for (unsigned j=0;j<items.size();++j) {
                    auto p=disguise(cover,items,250001,2,j);
                    if (p.id==item.id) { item=std::move(p); break; }
                }
                break;
            }
            CHECK(item.disguised());
        }
        std::uint64_t mask=0;
        for (const auto& v:vehicles) {
            if (item.illegal) CHECK(!warehouse_quote(v,items[item.id],{100,900}));
            auto q=warehouse_quote(v,item,{100,900});
            if (!q) continue;
            CHECK(v.slot<64);
            mask|=1ull<<v.slot;
            auto run=shipment(v,item);
            run.step(DepotAction::load);
            CHECK(run.state().cargo>0 && run.state().cargo==std::llround(q->lot.kg));
            run.step(DepotAction::drop);
            CHECK(run.finished() && run.events().back().name=="forfeited" && !run.state().cargo);
            const auto debit=run.transaction_micro();
            run.step(DepotAction::drop);
            CHECK(debit==-std::llround(q->lot.full_value*1e6) && debit==run.transaction_micro());
        }
        std::cout<<item.id<<' '<<mask;
        if (item.fuel) {
            CHECK(mask==0);
            std::cout<<'\n';
            continue;
        }
        const unsigned slot=item.body==truck ? 21 : 0;
        auto run=shipment(vehicles.at(slot),item);
        run.step(DepotAction::load);
        CHECK(!run.impact(2));
        run.impact(20);
        const auto predicted=run.fee();
        for (unsigned j=0;j<90*hz && !run.finished();++j) run.step();
        CHECK(run.success() && run.paid_cents()==predicted && run.events().back().name=="paid");
        const auto paid=run.transaction_micro();
        run.step(DepotAction::drop);
        CHECK(run.transaction_micro()==paid);
        const auto& lot=run.shipment();
        std::cout<<' '<<slot<<' '<<std::llround(lot.quantity*1e6)<<' '<<std::llround(lot.kg*1000)
                 <<' '<<std::llround(lot.m3*1000)<<' '<<std::llround(lot.rate*100)
                 <<' '<<std::llround(run.integrity()*1e6)<<' '<<paid<<' '<<run.state().received<<'\n';
    }
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==3 && Name{argv[1]}=="--routes") return routes(argv[2]);
    if (argc==4 && Name{argv[1]}=="--cargo") return scan(argv[2],argv[3]);
    return atomic_main(argc,argv,run);
}
