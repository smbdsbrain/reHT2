#include "atomic.hpp"
#include "check.hpp"

#include <reht2/assets/variants.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>

#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;
using namespace session;
using Status=HireStatus;
using Work=WorkStatus;
constexpr auto km=1000000u;
constexpr Money price=100000000, fee=7000000, total=price+fee;
const std::string car=R"((vehicle LIGHT1 "Car" 0 car (dumb trucker) 35 102 ()))";
const std::string lorry=R"((vehicle BOX "Truck" 1 lorry trucker 100 200 ()))";
const std::string tractor=R"((vehicle CAB "Semi" 3 tractor trucker 400 450 (TANK)))";
const std::string tank=R"((vehicle TANK "Tank" 1 semitrailer none 0 101 () 1))";

assets::Catalog catalog() {
    assets::Catalog data{};
    data.bounds={1,2,3,4,4};
    for (const auto& key:{"Car","Truck","Semi","Tank"}) {
        VehicleSpec spec{};
        spec.slot=static_cast<std::uint32_t>(data.vehicles.size());
        spec.key=key;
        spec.capacity={1000,10};
        data.vehicles.push_back(spec);
    }
    return data;
}

base::Result<assets::Variants> read_table(std::string_view text) {
    return assets::load_variants("test",{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()},catalog());
}

void table_test(std::string_view name) {
    auto bad=[](const auto& s){return std::holds_alternative<base::Diagnostic>(read_table(s));};
    const auto text="(\n"+lorry+tractor+tank+car+")";
    if (name=="var") {
        const auto rows=std::get<assets::Variants>(read_table(text));
        CHECK(rows.size()==4 && rows[0].id==0 && rows[0].slot==1);
        CHECK(rows[0].price==100 && rows[0].horsepower==200 && rows[0].capacity.kg==1000);
        CHECK(rows[1].trailers.size()==1 && rows[1].trailers[0]==2 && rows[2].tanker);
        CHECK(rows[3].kind==VehicleKind::car && rows[3].trucker && rows[3].traffic);
    } else if (name=="truncated") {
        for (std::size_t n=0;n<text.size();++n) CHECK(bad(std::string_view(text).substr(0,n)));
        CHECK(bad("()") && bad(text+"!") && bad("("+car+car+")"));
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_variants("",{})));
        const auto* p=reinterpret_cast<const std::uint8_t*>(text.data());
        CHECK(std::holds_alternative<base::Diagnostic>(
            formats::parse_variants("",{p,formats::variants_limit+1})));
    } else if (name=="links") {
        CHECK(bad("("+tractor+")"));
        CHECK(bad(R"(((vehicle X "Missing" 0 car dumb 40 170 ())))"));
        CHECK(bad(R"(((vehicle X "Truck" 0 car dumb 40 170 ())))"));
        CHECK(bad(R"(((vehicle X "Semi" 1 tractor trucker 40 201 (X))))"));
        CHECK(bad(R"(((vehicle X "Semi" 1 tractor trucker 40 201 (TANK TANK))))"));
        auto data=catalog();
        data.vehicles[1].key="Car";
        const auto* p=reinterpret_cast<const std::uint8_t*>(text.data());
        CHECK(std::holds_alternative<base::Diagnostic>(assets::load_variants("",{p,text.size()},data)));
    } else if (name=="fields") {
        for (const auto& body:{"() 12 27 ()","mafia 1 -2 ()","dumb 1 0 ()","none 1 2 ()",
                               "dumb 4294967296 1 ()","(dumb dumb) 12 27 ()","xx 1 2 ()",
                               "dumb 12 10 () 1","dumb 12 10 (X)","trucker 0 1 ()"})
            CHECK(bad(std::string(R"(((vehicle A "Car" 1 car )")+body+"))"));
        CHECK(bad(R"(((vehicle X "Car" 256 car dumb 1 1 ())))"));
        CHECK(bad(R"(((vehicle X "Tank" 1 semitrailer trucker 0 1 ())))"));
    } else CHECK(false);
}

Candidate driver() {
    Candidate c;
    c.vehicle.kind=VehicleKind::lorry;
    c.vehicle.trucker=true;
    c.vehicle.price=100;
    c.fee=fee;
    return c;
}

Companies firm(Money funds=total+fee*3, unsigned licences=1) {
    Companies company;
    Licences book;
    for (unsigned i=0;i<licences;++i) CHECK(book.grant(0,100+10*i));
    CHECK(company.add(1,funds,driver(),std::move(book)));
    CHECK(company.add(2,0,driver()));
    return company;
}

void hire_test(std::string_view name) {
    auto c=firm();
    const auto& a=*c.find(1);
    const auto& b=*c.find(2);
    if (name=="identity") {
        CHECK(!c.add(1,price) && !c.add(0,price) && !c.find(0));
        CHECK(c.hire(1,1,1)==Status::self && c.hire(1,12,1)==Status::unknown);
        CHECK(c.hire(1,2,1,false)==Status::declined);
        CHECK(a.cash==total+fee*3 && a.licences.count()==1 && !a.logo && !b.employer);
    } else if (name=="qualification") {
        auto npc=driver();
        npc.vehicle.trucker=false;
        CHECK(c.add(3,0,npc) && c.hire(1,3,1)==Status::ineligible);
        CHECK(c.hire(1,2,2)==Status::hired);
        CHECK(c.hire(1,2,3)==Status::busy && c.hire(2,1,3)==Status::busy);
        CHECK(c.hire(2,3,3)==Status::busy && c.hire(3,1,3)==Status::busy);
        CHECK(c.hire(3,2,3)==Status::busy && c.employees(1)==1 && !c.employees(0));
    } else if (name=="deadline") {
        CHECK(c.hire(2,1,1)==Status::no_licence);
        CHECK(c.hire(1,2,100)==Status::hired && !a.licences.count());
        auto other=firm();
        CHECK(other.hire(1,2,101)==Status::no_licence && !other.find(1)->licences.count());
        CHECK(!other.find(2)->cash && !other.find(2)->employer && other.find(1)->cash==total+fee*3);
    } else if (name=="funds") {
        for (Money cash:{Money{-1},price,total-1,total,total+1}) {
            auto f=firm(cash);
            const auto result=f.hire(1,2,100);
            if (cash<=total) {
                CHECK(result==Status::funds && f.find(1)->licences.count()==1);
                CHECK(f.find(1)->cash==cash && !f.find(2)->cash && !f.find(1)->logo);
            } else CHECK(result==Status::hired && f.find(1)->cash==1 && f.find(2)->cash==total);
        }
    } else if (name=="load") {
        auto loaded=driver();
        loaded.cargo=fee*2;
        loaded.equipment=fee;
        CHECK(loaded.cost()==a.cash && c.add(3,10,loaded) && c.hire(1,3,1)==Status::funds);
        --loaded.cargo;
        CHECK(c.add(4,10,loaded) && c.hire(1,4,2)==Status::hired);
        CHECK(a.cash==1 && c.find(4)->cash==total+3*fee+9);
    } else if (name=="overflow") {
        auto x=driver();
        x.cargo=std::numeric_limits<Money>::max();
        CHECK(!x.cost());
        x.cargo=-1;
        CHECK(!x.cost());
        CHECK(c.add(3,std::numeric_limits<Money>::max(),driver()));
        CHECK(c.hire(1,3,1)==Status::overflow && a.licences.count()==1 && !a.logo);
    } else if (name=="logos") {
        Companies companies;
        for (unsigned i=1;i<=9;++i) {
            Licences l;
            CHECK(l.grant(1,10) && companies.add(i,2*total,{},l) && companies.add(100+i,0,driver()));
            if (i<=8) CHECK(companies.hire(i,i+100,1)==Status::hired && companies.find(i)->logo==i);
        }
        CHECK(companies.hire(9,109,1)==Status::no_logo && companies.find(9)->licences.count()==1);
        CHECK(companies.dismiss(3,103) && companies.hire(9,109,2)==Status::hired);
        CHECK(companies.find(9)->logo==3);
    } else if (name=="dismiss") {
        auto f=firm(3*total,2);
        CHECK(f.add(3,0,driver()) && f.hire(1,2,100)==Status::hired);
        CHECK(f.find(1)->licences.first()==110 && f.hire(1,3,110)==Status::hired);
        CHECK(f.employees(1)==2 && !f.dismiss(2,3));
        CHECK(f.dismiss(1,2) && f.find(1)->logo && !f.dismiss(1,2));
        CHECK(f.dismiss(1,3) && !f.find(1)->logo && f.find(1)->cash==total+2*price);
    } else CHECK(false);
}

void work_test(std::string_view name) {
    auto c=firm();
    CHECK(c.hire(1,2,1)==Status::hired);
    const auto& a=*c.find(1);
    const auto& b=*c.find(2);
    if (name=="odometer") {
        CHECK(c.travel(2,0).status==Work::active && !b.used_mm);
        CHECK(!c.travel(2,10*km-1).paid && b.used_mm==10*km-1);
        CHECK(!c.travel(2,1).paid && b.used_mm==10*km && b.cash==total);
        CHECK(c.travel(2,1).paid==fee && b.used_mm==1 && a.cash==2*fee);
        CHECK(!c.travel(2,10*km-1).paid && b.used_mm==10*km);
    } else if (name=="renew") {
        const auto result=c.travel(2,35*km);
        CHECK(result.renewals==3 && result.paid==3*fee && result.status==Work::active);
        CHECK(b.used_mm==5*km && !a.cash && b.cash==total+3*fee && b.employer==1);
        CHECK(c.travel(2,5*km).status==Work::active && c.travel(2,1).status==Work::left);
        CHECK(!b.employer && !b.used_mm && !a.logo && c.travel(2,1).status==Work::inactive);
    } else if (name=="leave") {
        const auto result=c.travel(2,std::numeric_limits<std::uint64_t>::max());
        CHECK(result.status==Work::left && result.renewals==3 && result.paid==3*fee);
        CHECK(a.cash==price && !b.employer && !a.logo && b.cash==4*fee && result.returned==price);
        CHECK(!c.settle_order(2,price) && !c.settle_order(0,price));
    } else if (name=="split") {
        auto other=c;
        for (auto mm:{5*km,5*km,14*km,6*km+1}) CHECK(other.travel(2,mm).status==Work::active);
        CHECK(c.travel(2,30*km+1).status==Work::active);
        CHECK(b.used_mm==other.find(2)->used_mm && a.cash==other.find(1)->cash);
        CHECK(b.cash==other.find(2)->cash);
    } else if (name=="debt") {
        CHECK(!c.settle_order(2,std::numeric_limits<Money>::max()));
        CHECK(c.settle_order(2,-4*fee) && a.cash==-fee && b.cash==total);
        CHECK(c.travel(2,11*km).status==Work::left && a.cash==price-fee);
    } else if (name=="two") {
        auto f=firm(2*total+1,2);
        CHECK(f.add(3,0,driver()) && f.hire(1,2,1)==Status::hired && f.hire(1,3,1)==Status::hired);
        CHECK(f.travel(2,11*km).status==Work::left && f.employees(1)==1 && f.find(1)->logo);
        CHECK(f.find(1)->cash==price+1 && f.travel(3,11*km).status==Work::active);
        CHECK(f.settle_order(3,-price+fee));
        CHECK(f.travel(3,11*km).status==Work::left && !f.employees(1) && !f.find(1)->logo);
    } else CHECK(false);
}

Delivery leg(std::uint64_t opening,bool player,std::uint32_t slot=0,unsigned previous=0) {
    auto spec=synthetic_vehicle();
    spec.slot=slot;
    spec.body=Body::truck;
    spec.capacity={1000,10};
    Order order;
    order.from="0101";
    order.to="0200";
    Product item{"ITEM",0,Body::truck,5,.25,100,.8,.75};
    order.bill=Waybill{"ITEM",slot,0,1000000000,opening,0,0,item};
    Itinerary r;
    r.from=order.from;
    r.to=order.to;
    r.marks={{{0,0,0},0},{{1000,0,0},1000000}};
    r.legs={{"unit",1000000,false}};
    r.pricing=FreightDistances{1000,2500};
    r.receiver=ReceivingArea{{1000,0,0},1,0,7.5,2,2,200};
    auto g=std::get<Delivery>(Delivery::create(order,std::move(r),spec));
    std::vector<Entrant> grid;
    if (player) grid.push_back({spec,45*hz,Location{10,0,0}});
    CHECK(g.enable_race({},grid,{},previous));
    return g;
}

void flow_test(std::string_view name) {
    auto player=leg(total,true);
    CHECK(!Employment::after(player));
    player.step(DepotAction::load);
    while (!player.finished()) player.step();
    CHECK(player.success() && player.finish_race() && player.place()==1);
    auto game=Employment::after(player).value();
    CHECK(game.now()==player.state().tick && game.invite(2,driver()));
    const auto* owner=game.roster().find(1);
    CHECK(owner->licences.count()==1 && owner->cash==player.balance_micro());
    auto job=leg(0,false);
    CHECK(!game.work(2,job));
    CHECK(game.hire(2,false)==Status::declined && game.hire(2)==Status::hired);
    CHECK(!owner->licences.count() && game.hire(2)==Status::busy);
    CHECK(owner->cash==player.transaction_micro() && game.roster().find(2)->cash==total);
    if (name=="map") {
        std::vector<WorkerPosition> history;
        const auto report=game.work(2,job,&history);
        CHECK(report && report->delivered && history.size()>10 && history.front().tick==1);
        CHECK(history.back().tick==report->ticks && history.back().position[0]>980.);
        for (std::size_t i=1;i<history.size();++i)
            CHECK(history[i].tick>history[i-1].tick && history[i].tick-history[i-1].tick<=2*hz);
    } else if (name=="haul") {
        const auto before=owner->cash;
        const auto report=game.work(2,job);
        CHECK(report && report->delivered && !report->left && report->ticks==job.state().tick);
        CHECK(report->distance_mm>980000 && !report->renewals && !report->wages);
        CHECK(report->transaction==job.transaction_micro() && owner->cash==before+report->transaction);
        CHECK(game.now()==player.state().tick+job.state().tick && !game.work(2,job));
        CHECK(owner->cash==before+report->transaction);
    } else if (name=="reject") {
        auto wrong=leg(0,false,3);
        auto prepaid=leg(1,false);
        CHECK(!game.work(2,wrong) && !game.work(2,prepaid) && !game.work(3,job));
        CHECK(!wrong.state().tick && !prepaid.state().tick && !job.state().tick);
        CHECK(game.now()==player.state().tick && owner->cash==player.transaction_micro());
    } else CHECK(false);
}

void market_hire() {
    const auto truck=driver().vehicle;
    const std::vector<Variant> fleet{truck};
    const ParkingSites sites{{62,SiteKind::market,0,{5,7,0},true}};
    auto game=Employment::start(truck,3*total).value();
    CHECK(game.populate(sites,fleet,7,{0,0,0,1}));
    auto player=leg(3*total,true);
    player.step(DepotAction::load);
    while (!player.finished()) player.step();
    CHECK(game.receive(player) && game.roster().find(1)->licences.count()==1);
    const auto file=game.save({});
    auto copy=std::get<Employment>(Employment::load({file.data(),file.size()},{},fleet,sites));
    CHECK(copy.hire_here({5,7,0},fleet,fee)==Status::hired);
    CHECK(copy.roster().find(1)->cash==player.balance_micro()-total);
    CHECK(copy.roster().find(1)->licences.count()==0 && copy.roster().find(2)->cash==total);
    CHECK(copy.market()->stands().empty() && copy.hire_here({5,7,0},fleet,fee)==Status::unknown);
    auto job=leg(0,false);
    CHECK(copy.work(2,job)->delivered);
    const auto after=copy.save({});
    auto again=std::get<Employment>(Employment::load({after.data(),after.size()},{},fleet,sites));
    CHECK(again.market()->stands().empty() && again.roster().employees(1)==1);
    CHECK(again.save({})==after);
}

void garage_flow() {
    auto car0=driver().vehicle;
    auto car1=car0;
    car1.id=car1.slot=1;
    car1.price+=1;
    const std::vector<Variant> fleet{car0,car1};
    DealerCatalog offers;
    offers.models={{0},{1}};
    auto game=Employment::start(car0,4*total).value();
    CHECK(game.deal(offers,fleet,{Deal::reserve,1,fee})==DealStatus::reserved);
    const auto cash=game.roster().find(1)->cash;
    auto wrong=leg(static_cast<std::uint64_t>(cash),true,1);
    auto right=leg(static_cast<std::uint64_t>(cash),true);
    for (auto* trip:{&wrong,&right}) {
        trip->step(DepotAction::load);
        while (!trip->finished()) trip->step();
        CHECK(trip->success());
    }
    CHECK(!game.receive(wrong) && game.now()==0);
    CHECK(game.receive(right) && game.roster().find(1)->licences.count()==1);
    CHECK(game.invite(2,driver()) && game.hire(2)==Status::hired);
    const auto bytes=game.save({});
    auto copy=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},fleet));
    CHECK(copy.save({})==bytes && copy.garage()->reserved->id==1);
    CHECK(copy.deal(offers,fleet,{Deal::collect})==DealStatus::bought);
    CHECK(copy.roster().find(1)->cash==game.roster().find(1)->cash-1000000);
    CHECK(copy.roster().find(2)->cash==total && copy.roster().find(2)->employer==1);
    CHECK(!copy.garage()->reserved && copy.garage()->owned.slot==1);
}

void save_test(std::string_view name) {
    auto paid=leg(2*total,true);
    paid.step(DepotAction::load);
    while (!paid.finished()) paid.step();
    CHECK(paid.success());
    constexpr CompanyInputs inputs{12,34,56,78};
    const std::vector<Variant> fleet{driver().vehicle};
    auto game=Employment::after(paid,std::uint64_t{1}<<36).value();
    CHECK(game.now()==(std::uint64_t{1}<<36)+paid.state().tick);
    const auto parse=[&](const auto& file) {
        return Employment::load({file.data(),file.size()},inputs,fleet);
    };
    const auto broken=[&](const auto& file) {
        return std::holds_alternative<base::Diagnostic>(parse(file));
    };
    const auto fresh=game.save(inputs);
    CHECK(fresh.size()==132 && fresh[4]==8);
    if (name=="licence") {
        auto copy=std::get<Employment>(parse(fresh));
        CHECK(copy.now()==game.now() && copy.save(inputs)==fresh);
        const auto* a=copy.roster().find(1);
        CHECK(a->licences.first()==game.roster().find(1)->licences.first());
        CHECK(copy.invite(2,driver()) && copy.hire(2)==Status::hired);
        CHECK(a->licences.count()==0 && game.roster().find(1)->licences.count()==1);
        CHECK(!copy.receive(paid));
        CHECK(!Employment::after(paid,std::numeric_limits<std::uint64_t>::max()));
        return;
    }
    if (name=="continue") {
        auto copy=std::get<Employment>(parse(fresh));
        const auto* a=copy.roster().find(1);
        auto job=leg(static_cast<std::uint64_t>(a->cash),true,0,copy.consecutive_wins());
        CHECK(!copy.receive(job) && copy.save(inputs)==fresh);
        job.step(DepotAction::load);
        while (!job.finished()) job.step();
        CHECK(job.success() && copy.receive(job));
        CHECK(a->licences.count()==2 && a->licences.first()<a->licences.last());
        const auto bytes=copy.save(inputs);
        CHECK(std::get<Employment>(parse(bytes)).save(inputs)==bytes);
        CHECK(copy.now()==game.now()+job.state().tick && a->cash==job.balance_micro());
        CHECK(!copy.receive(job));
        return;
    }
    CHECK(game.invite(2,driver()) && game.hire(2)==Status::hired);
    auto job=leg(0,false);
    CHECK(game.work(2,job)->delivered);
    const auto file=game.save(inputs);
    CHECK(file.size()==180 && file[4]==8);
    if (name=="contract") {
        auto copy=std::get<Employment>(parse(file));
        const auto* worker=copy.roster().find(2);
        CHECK(copy.save(inputs)==file && worker->employer==1 && worker->used_mm);
        CHECK(worker->cash==total && copy.roster().find(1)->logo==1);
        CHECK(copy.hire(2)==Status::busy);
        auto a=leg(0,false), b=leg(0,false);
        CHECK(copy.work(2,a)->delivered && game.work(2,b)->delivered);
        CHECK(copy.save(inputs)==game.save(inputs) && copy.save(inputs)!=file);
    } else if (name=="inputs") {
        const base::ByteView view{file.data(),file.size()};
        for (auto wrong:{CompanyInputs{1,34,56,78},CompanyInputs{12,1,56,78},
                        CompanyInputs{12,34,1,78},CompanyInputs{12,34,56,1}})
            CHECK(std::holds_alternative<base::Diagnostic>(Employment::load(view,wrong,fleet)));
        CHECK(std::holds_alternative<base::Diagnostic>(Employment::load(view,inputs,{})));
        CHECK(!valid_company_file({nullptr,file.size()}));
        CHECK(!valid_company_file({file.data(),company_limit+1}));
    } else if (name=="truncated") {
        for (std::size_t n=0;n<file.size();++n) {
            CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({file.data(),n},inputs,fleet)));
            auto bad=file;
            bad[n]^=1;
            CHECK(broken(bad));
        }
    } else if (name=="fields" || name=="signed") {
        const auto alter=[](auto data,std::size_t offset,std::uint32_t value) {
            const auto word=[&](std::size_t pos,std::uint32_t x) {
                for (unsigned j=0;j<4;++j) data[pos+j]=static_cast<std::uint8_t>(x>>(8*j));
            };
            word(offset,value);
            word(data.size()-4,session::detail::checksum({data.data(),data.size()-4}));
            return data;
        };
        if (name=="signed") {
            const auto negative=alter(alter(file,72,0),76,0x80000000u);
            const auto copy=std::get<Employment>(parse(negative));
            CHECK(copy.roster().find(1)->cash==std::numeric_limits<Money>::min());
            CHECK(copy.save(inputs)==negative);
            return;
        }
        // Recompute the file check so the individual invariant must reject it.
        for (auto offset:{52u,56u,60u,64u,68u,80u,84u,108u,116u,120u,124u,136u,164u})
            CHECK(broken(alter(file,offset,0xffffffffu)));
        // IDs may be sparse. The largest ID is valid, duplicating the owner is not.
        const auto sparse=std::get<Employment>(parse(alter(file,112,0xffffffffu)));
        CHECK(sparse.roster().find(0xffffffffu)->employer==1);
        CHECK(broken(alter(file,64,0)) && broken(alter(file,112,1)));
        CHECK(broken(alter(file,116,2)) && broken(alter(file,124,10*km+1)));
        CHECK(broken(alter(file,140,0)));
        CHECK(broken(alter(fresh,116,0)));
    } else CHECK(false);
}
} // namespace

int main(int argc,char** argv) {
    return atomic_main(argc,argv,[](std::string_view arg) {
        if (arg.substr(0,6)=="table.") table_test(arg.substr(6));
        else if (arg.substr(0,5)=="save.") save_test(arg.substr(5));
        else if (arg.substr(0,5)=="hire.") hire_test(arg.substr(5));
        else if (arg.substr(0,5)=="work.") work_test(arg.substr(5));
        else if (arg=="flow.market") market_hire();
        else if (arg=="flow.garage") garage_flow();
        else if (arg.substr(0,5)=="flow.") flow_test(arg.substr(5));
        else CHECK(false);
        return true;
    });
}
