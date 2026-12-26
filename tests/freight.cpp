#include "atomic.hpp"
#include "store.hpp"

#include <reht2/assets/catalog.hpp>
#include <reht2/assets/goods.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/checkpoint.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/session/load_sheet.hpp>

#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using Products = std::vector<Product>;
constexpr auto nan_value = std::numeric_limits<double>::quiet_NaN();

base::Result<Products> parse(std::string_view s) {
    return assets::load_goods("test",{reinterpret_cast<const std::uint8_t*>(s.data()),s.size()});
}

void formats_test(std::string_view name) {
    const std::string a=R"((ITEM BOX 5 0.25 (7 100 0.8 (trucks)) 0.75 42 "Item 1\""))";
    const std::string b=R"((SMALL BOX 1 0.1 (0 1#e+006 0.2 (cars illegal formafia) 1.3) 1 42 "Other"))";
    const auto text="(\r\r\n"+a+"\r\n"+b+")";
    auto bad=[](const auto& s) { return std::holds_alternative<base::Diagnostic>(parse(s)); };
    if (name=="rows") {
        const auto rows=std::get<Products>(parse(text));
        CHECK(rows.size()==2 && rows[0].id==0 && rows[1].id==1);
        CHECK(rows[0].key=="ITEM" && rows[0].body==Body::truck && rows[0].unit_kg==5);
        CHECK(rows[0].unit_m3==.25 && rows[0].pricing==.8 && rows[0].resistance==.75);
        CHECK(rows[1].body==Body::car && rows[1].illegal && rows[1].mafia && rows[1].unit_value==1e6);
    } else if (name=="cuts") {
        for (std::size_t n=0;n<text.size();++n) CHECK(bad(std::string_view(text).substr(0,n)));
        CHECK(bad("()") && bad(text+"!") && bad("("+a+a+")"));
        CHECK(bad(std::string(formats::goods_limit+1,' ')));
        CHECK(std::holds_alternative<base::Diagnostic>(parse(std::string_view{})));
    } else if (name=="errors") {
        for (const auto& token:{"0","-3","nan","inf","1#e+100","1,5","1e-900"}) {
            auto s=text;
            CHECK(bad(s.replace(s.find(" 5 ")+1,1,token)));
        }
        for (const auto& token:{"","cars trucks","trucks trucks","other"}) {
            auto s=text;
            CHECK(bad(s.replace(s.find("trucks"),6,token)));
        }
        CHECK(bad(std::string(text).replace(text.find("0.75"),4,"1.01")));
        CHECK(bad(std::string(text).replace(text.find("1.3"),3,"")));
        CHECK(bad(std::string(text).replace(text.find("Item"),4,"\\x")));
    } else if (name=="tech") {
        auto bytes=fixture::tech(3);
        fixture::put(bytes,33,1);
        fixture::put(bytes,37,2);
        const auto slot=57+2416;
        fixture::put_float(bytes,slot+272,2400);
        fixture::put_float(bytes,slot+276,600);
        fixture::put_float(bytes,slot+280,1.3f);
        fixture::put_float(bytes,slot+284,3.2f);
        fixture::Store store({{"vehicle.tech",bytes},{"env/zx.way",fixture::way()}});
        auto v=std::get<assets::Catalog>(assets::load_catalog(store)).vehicles;
        CHECK(v[0].body==Body::car && v[1].body==Body::truck && v[2].body==Body::none);
        CHECK(v[1].capacity.kg==2400 && v[1].capacity.m3==static_cast<double>(1.3f)*3.2f);
        for (auto off:{272u,280u,284u}) {
            auto broken=bytes;
            fixture::put(broken,slot+off,0x7f800000);
            auto result=formats::parse_tech("bad",{broken.data(),broken.size()});
            CHECK(std::get<base::Diagnostic>(result).offset==slot+off);
        }
    } else CHECK(false);
}

VehicleSpec truck() {
    auto v=synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    return v;
}

Product item() { return {"ITEM",0,Body::truck,5,.25,100,.8,.75}; }

void capacity_test(std::string_view name) {
    auto v=truck();
    auto p=item();
    const auto lead=sim::offer(v,p,1000).value();
    if (name=="volume") {
        CHECK(lead.quantity==34 && lead.kg==170 && lead.m3==8.5 && lead.limit==Limit::volume);
        p.unit_m3=.24;
        const auto fractional=sim::offer(v,p,1000).value();
        CHECK(std::abs(fractional.quantity-35.41666666666667)<1e-12);
    } else if (name=="mass") {
        p.unit_kg=40;
        const auto heavy=sim::offer(v,p,1000).value();
        CHECK(heavy.limit==Limit::mass && heavy.kg==850 && heavy.quantity==21.25);
        p.unit_kg=25;
        CHECK(sim::offer(v,p,1000)->limit==Limit::mass);
    } else if (name=="remaining") {
        CHECK(sim::offer(v,p,1000,{950,1})->quantity==8.5);
        CHECK(sim::offer(v,p,1000,{100,9})->quantity==3.4);
        for (auto used:{Capacity{-1,0},Capacity{0,10},Capacity{1001,0},Capacity{0,nan_value}})
            CHECK(!sim::offer(v,p,1000,used));
    } else if (name=="types") {
        p.body=Body::car;
        CHECK(!sim::offer(v,p,1000) && !sim::competitor(v,p,lead));
        v.body=Body::car;
        CHECK(sim::offer(v,p,1000));
        p.fuel=true;
        CHECK(!sim::offer(v,p,1000));
        p.fuel=false;
        p.illegal=true;
        CHECK(!sim::offer(v,p,1000));
        p.illegal=false;
        v.body=Body::none;
        CHECK(!sim::offer(v,p,1000));
    } else if (name=="invalid") {
        for (double bad:{0.,-1.,nan_value,1e99}) {
            auto broken=p;
            broken.unit_kg=bad;
            CHECK(!sim::offer(v,broken,1000));
            broken=p;
            broken.unit_m3=bad;
            CHECK(!sim::offer(v,broken,1000));
            CHECK(!sim::offer(v,p,bad));
        }
        v.capacity.m3=0;
        CHECK(!sim::offer(v,p,1000));
    } else if (name=="rate") {
        const auto full=std::sqrt(3400.)*10;
        CHECK(std::abs(lead.full_value-full)<1e-10);
        CHECK(std::abs(lead.rate-(345+.12*full))<1e-10);
        CHECK(std::abs(sim::offer(v,p,2000)->rate-lead.rate-345)<1e-10);
        p.body=v.body=Body::car;
        CHECK(std::abs(lead.rate-sim::offer(v,p,1000)->rate-225)<1e-10);
        p.resistance=.1;
        CHECK(std::abs(lead.rate-sim::offer(v,p,1000)->rate-225)<1e-10);
    } else if (name=="rival") {
        v.capacity.m3=20;
        const auto other=sim::competitor(v,p,lead).value();
        CHECK(other.quantity==80 && std::abs(other.rate/lead.rate-80./34)<1e-12);
        CHECK(sim::offer(v,p,1000)->quantity==68);
        CHECK(!sim::competitor(v,p,{}));
    } else CHECK(false);
}

void road_test(std::string_view name) {
    // Two loading gates, one receiving bay and two paths. The 800 m direct
    // path has a longer alternative of 500+500 m.
    const Location town{-30,0,0}, start{0,0,0}, bend{400,300,0}, goal{800,0,0};
    formats::Room room{"unit",{},{}};
    room.nodes={{"node_store_0100",town,{},0},{"node_store_0101",start,{},0},
                {"node_store_0200",goal,{},0}};
    auto edge=[](Location a,Location b,unsigned flags=0,unsigned kind=1) {
        formats::Segment s{};
        s.points={a,b};
        s.flags=flags;
        s.lanes=kind;
        return s;
    };
    room.segments={edge(town,start,0,2),edge(start,goal),edge(start,bend),edge(bend,goal)};
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",0,0,1000000000,0,0,0,item()};
    auto plan=[&] {
        assets::Catalog catalog{};
        catalog.maps.push_back({"road.way",1,{"zx",{room},{}}});
        return assets::plan(catalog,o,1);
    };
    auto& direct=room.segments[1];
    if (name=="missing") {
        room.nodes.erase(room.nodes.begin());
        CHECK(std::get<base::Diagnostic>(plan()).reason=="unknown_depot");
    } else if (name=="weights") {
        direct.lanes=3;
        room.segments.resize(2);
        const auto route=std::get<Itinerary>(plan());
        CHECK(route.metres==800 && route.length()==800000);
        CHECK(route.pricing->load_m==1600 && route.pricing->town_m==1645);
        const auto card=sim::warehouse_quote(truck(),item(),*route.pricing).value();
        CHECK(card.seconds==164.5 && card.lot.rate==sim::offer(truck(),item(),1600)->rate);
    } else if (name=="legacy") {
        direct.lanes=3;
        direct.flags=64;
        o.bill->product.reset();
        const auto route=std::get<Itinerary>(plan());
        CHECK(!route.pricing && route.metres==800);
    } else if (name=="seam" || name=="ambiguous" || name=="gap") {
        room.segments={edge(town,start),edge(start,{400,0,0}),
                       edge({name=="gap"?400.001:400.00004,0,0},goal)};
        if (name=="ambiguous") room.segments.push_back(edge({400.00002,0,0},bend));
        if (name=="seam") {
            const auto route=std::get<Itinerary>(plan());
            CHECK(route.legs.size()==2 && route.marks.size()==3 && route.length()==800000);
            CHECK(std::abs(route.pricing->load_m-799.99996)<1e-8);
            o.bill->product.reset();
        }
        CHECK(std::get<base::Diagnostic>(plan()).reason=="unreachable");
    } else {
        if (name=="bypass") direct.lanes=2;
        else if (name=="no_entry") direct.flags=64;
        else if (name=="direction" || name=="reverse") {
            if (name=="reverse") direct.points={goal,start};
            direct.flags=name=="reverse" ? 8 : 4;
            CHECK(std::get<Itinerary>(plan()).metres==800);
            direct.flags=name=="reverse" ? 4 : 8;
        } else CHECK(false);
        const auto route=std::get<Itinerary>(plan());
        CHECK(route.metres==1000 && route.pricing->load_m==1000 && route.pricing->town_m==1045);
    }
}

Delivery game(std::uint32_t seconds=90) {
    auto v=truck();
    Order o;
    o.from="0101";
    o.to="0200";
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,1000000,0,0,item()};
    CHECK(seconds>0);
    Itinerary r;
    r.from=o.from;
    r.to=o.to;
    r.marks={{{0,0,0},0},{{250,0,0},250000}};
    r.legs={{"unit",250000,false}};
    r.pricing=FreightDistances{250,seconds*10.};
    r.receiver=ReceivingArea{{250,2,0},1,0,7.5,2,2,200};
    return std::get<Delivery>(Delivery::create(o,std::move(r),v));
}

void sheet_test(std::string_view name) {
    auto v=truck();
    auto goods=item();
    if (name=="mass") goods.unit_kg=40.;
    if (name=="tie") goods.unit_kg=25.;
    if (name=="mask") { goods.illegal=true; goods.declared="COFFEE"; }
    if (name=="item_length") goods.key=std::string(1000,'G');
    const auto quote=sim::warehouse_quote(v,goods,{1000,2500}).value();
    const auto& lot=quote.lot;
    sim::DepotCard card{{104,3,goods.body,goods},quote};
    LoadStatus state{1.,1,false,480,250*hz};
    const auto calc=[&](){return load_estimate(lot,v.capacity,state);};
    const auto full=calc();
    const auto preview=load_lines(card,v.capacity,nullptr);
    if (name=="volume") CHECK(full.spare.kg==830 && full.spare.m3==1.5 && preview[3].find("VOLUME")!=std::string::npos);
    else if (name=="mass") CHECK(full.spare.kg==150 && full.spare.m3==4.6875 && preview[3]=="QTY   21.25    LIMIT MASS");
    else if (name=="tie") CHECK(lot.limit==Limit::mass && full.spare.kg==150 && full.spare.m3==1.5);
    else if (name=="max") CHECK(full.maximum==std::llround(4.5*(115+.4*std::sqrt(3400.))*1.e6));
    else if (name=="same") CHECK(full.net==full.maximum && full.base==std::llround(lot.rate*1.e6));
    else if (name=="length") CHECK(full.left==246*hz && load_lines(card,v.capacity,&state)[4]=="FRAGILITY 25%   TIME 04:10   LEFT 04:06");
    else if (name=="units1" || name=="units4" || name=="units9") {
        const auto n=double(name.back()-'0');
        const auto parcel=sim::specified(goods,n,1000).value();
        auto bill=load_estimate(parcel,v.capacity,state);
        CHECK(bill.base==345000000+12000000*static_cast<int>(std::sqrt(n)));
        CHECK(bill.spare.kg==1000-5*n && bill.spare.m3==10-.25*n);
    } else if (name=="distance") {
        const auto second=sim::warehouse_quote(v,goods,{2000,2500}).value();
        CHECK(quote.seconds==second.seconds && full.base+345000000==load_estimate(second.lot,v.capacity,state).base);
    } else if (name=="price") {
        goods.pricing=.2;
        const auto second=sim::warehouse_quote(v,goods,{1000,2500}).value();
        CHECK(second.lot.quantity==lot.quantity && second.lot.rate>lot.rate);
    } else if (name=="minimum") {
        CHECK(!sim::specified(goods,0,100) && !sim::specified(goods,1,99) && sim::specified(goods,.001,100));
    } else if (name=="nominal") {
        state.elapsed=0; CHECK(calc().net==full.net);
        state.elapsed=state.deadline; CHECK(calc().net==full.net);
    } else if (name=="bonus") CHECK(full.bonus && full.net>full.base);
    else if (name=="behind") { state.place=2;CHECK(!calc().bonus && calc().net==full.base); }
    else if (name=="last") { state.place=6;CHECK(calc().net==full.base); }
    else if (name=="overtake") {
        state.place=2;const auto before=calc().net;state.place=1;
        CHECK(calc().net>before && calc().net==full.net);
    } else if (name=="locked") { state.rival_finished=true; CHECK(!calc().bonus && calc().net==full.base); }
    else if (name=="ontime") { state.elapsed=state.deadline; CHECK(!calc().left && !calc().expired && calc().bonus); }
    else if (name=="timeout") { state.elapsed=state.deadline+1;CHECK(calc().expired && calc().net==-std::llround(lot.full_value*1.e6)); }
    else if (name=="claim") {
        state.integrity=sim::after_impact(1,goods.resistance,20);
        CHECK(calc().damage==std::llround(lot.full_value*100000) && calc().net==std::llround((lot.rate*1.5-lot.full_value*.1)*1.e6));
    } else if (name=="no_damage") { state.integrity=sim::after_impact(1,1,100);CHECK(!calc().damage && calc().net==full.maximum); }
    else if (name=="fragile") { state.integrity=sim::after_impact(1,0,50);CHECK(calc().lost && calc().net==-calc().damage); }
    else if (name=="missing") { state.integrity=.009;CHECK(calc().lost && !calc().bonus && calc().net<0); }
    else if (name=="negative") { state.integrity=.01;state.place=2;CHECK(!calc().lost && calc().net<0); }
    else if (name=="preview") {
        CHECK(preview.size()==6 && preview[0]=="0104 > 0300   ITEM" && preview[4]=="FRAGILITY 25%   TIME 04:10");
        card.terms.seconds=1738.389;
        CHECK(load_lines(card,v.capacity,nullptr)[4]=="FRAGILITY 25%   TIME 28:58");
    }
    else if (name=="terms") CHECK(preview[1]=="LOAD  0.17 T    8.50 M3" && preview[2]=="FREE  830.00 KG    1.50 M3");
    else if (name=="mask") CHECK(preview[0]=="0104 > 0300   COFFEE");
    else if (name=="item_length") {for (const auto& row:load_lines(card,v.capacity,&state)) CHECK(row.size()<=44);}
    else if (name=="damage") {state.integrity=.625;CHECK(load_lines(card,v.capacity,&state)[6].find("INTACT 62.50%")==0);}
    else {
        auto run=game(name=="late" ? 10 : 90);
        run.step(DepotAction::load);
        if (name=="paid") CHECK(run.rival_arrived() && run.impact(20));
        if (name=="lost") CHECK(run.impact(1e6));
        LoadStatus race{run.integrity(),1,run.ahead(),run.state().tick,run.deadline()};
        if (name=="late") race.elapsed=race.deadline+1;
        const auto estimate=load_estimate(run.shipment(),v.capacity,race);
        while (!run.finished()) {
            if (name=="late") run.step(DepotAction::none,DriveKey::release);
            else run.step();
        }
        CHECK(estimate.net==run.transaction_micro());
        if (name=="lost") CHECK(estimate.lost && !run.success());
        else if (name=="late") CHECK(estimate.expired && !run.success());
        else if (name=="first") CHECK(estimate.bonus && run.success());
        else if (name=="paid") CHECK(!estimate.bonus && run.success());
        else CHECK(false);
    }
}

void session_test(std::string_view name) {
    auto run=game(name=="deadline" ? 10 : 90);
    const auto& s=run.state();
    const auto original=run.fee();
    CHECK(!run.impact(100) && !run.rival_arrived() && checkpoint(run).empty());
    run.step(DepotAction::drop);
    CHECK(s.tick==0 && !s.cargo && run.integrity()==1);
    run.step(DepotAction::load);
    CHECK(s.tick==1 && s.cargo==170 && s.balance==100);
    if (name=="load") {
        run.step(DepotAction::load);
        CHECK(s.cargo==170 && run.events().size()==3 && run.fee()==original);
    } else if (name=="threshold") {
        CHECK(sim::after_impact(1,0,2)==1 && sim::after_impact(1,0,2.1)<1);
        CHECK(sim::after_impact(1,.875,3.9)==1 && sim::after_impact(1,.875,4)==.99);
        CHECK(!run.impact(nan_value) && !run.impact(2));
        CHECK(!sim::cargo_lost(.01) && sim::cargo_lost(.00999));
    } else if (name=="damage") {
        CHECK(run.impact(20) && run.impact(20));
        CHECK(std::abs(run.integrity()-.81)<1e-12 && s.cargo==170);
        CHECK(std::abs(run.charge()-run.shipment().full_value*.19)<1e-10);
        CHECK(run.fee()<original && s.balance==100 && !run.transaction_micro());
    } else if (name=="loss") {
        CHECK(run.impact(199) && run.finished() && run.events().back().name=="lost");
        CHECK(!run.success() && !s.cargo && !s.received && s.balance<0);
        const auto debit=run.transaction_micro();
        CHECK(debit==-std::llround(run.shipment().full_value*.995*1e6));
        CHECK(!run.impact(250) && !run.rival_arrived());
        run.step(DepotAction::drop);
        CHECK(run.transaction_micro()==debit);
    } else if (name=="destroyed") {
        CHECK(run.impact(1e6) && run.integrity()==0 && run.finished());
        CHECK(run.transaction_micro()==-std::llround(run.shipment().full_value*1e6));
    } else if (name=="deadline") {
        CHECK(run.impact(100));
        while (s.tick<10*hz && !run.finished()) run.step(DepotAction::none,DriveKey::release);
        CHECK(s.tick==10*hz && !run.finished() && s.cargo && s.balance==100);
        run.step();
        CHECK(s.tick==10*hz+1 && run.events().back().name=="expired" && !s.cargo && !s.received);
        CHECK(run.transaction_micro()==-std::llround(run.shipment().full_value*1e6));
        CHECK(s.balance<0);
    } else if (name=="drop") {
        CHECK(run.impact(100));
        run.step(DepotAction::drop);
        const auto debit=run.transaction_micro();
        CHECK(run.finished() && !s.cargo && debit==-std::llround(run.shipment().full_value*1e6));
        CHECK(run.balance_micro()==1000000+debit && s.balance<0);
        run.step(DepotAction::drop);
        CHECK(run.transaction_micro()==debit && run.events().back().name=="forfeited");
    } else if (name=="place" || name=="signed" || name=="first") {
        if (name!="first") {
            CHECK(run.rival_arrived() && !run.rival_arrived() && run.fee()<original);
            CHECK(run.gross()==run.rate());
        } else CHECK(run.gross()==run.rate()*1.5);
        if (name=="signed") CHECK(run.impact(100) && run.fee()<0);
        const auto prediction=run.fee();
        while (!run.finished()) run.step();
        CHECK(run.success() && s.received==170 && !s.cargo && run.paid_cents()==prediction);
        CHECK(s.balance==100+prediction);
        CHECK(!run.impact(300) && !run.rival_arrived());
        run.step(DepotAction::drop);
        CHECK(s.balance==100+prediction);
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view arg) {
    if (arg.substr(0,5)=="data.") formats_test(arg.substr(5));
    else if (arg.substr(0,5)=="pack.") capacity_test(arg.substr(5));
    else if (arg.substr(0,5)=="road.") road_test(arg.substr(5));
    else if (arg.substr(0,6)=="sheet.") sheet_test(arg.substr(6));
    else session_test(arg);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
