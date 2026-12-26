#include "atomic.hpp"
#include "check.hpp"

#include <reht2/assets/parking.hpp>
#include <reht2/session/employment.hpp>
#include <reht2/session/detail/record.hpp>

#include <limits>
#include <set>
#include <string_view>

namespace {
using namespace reht2;
using namespace sim;
using namespace model;
using namespace session;
using K=SiteKind;

const ParkingSites sites{{50,K::market,0,{0,0,0},true}, {80,K::market,0,{10,0,0},true},
                         {20,K::market,1,{50,0,0},true},{45,K::market,1,{60,0,0},false},
                         {90,K::used,0,{10,10,0},true},{12,K::hidden,0,{20,10,0},true},
                         {23,K::stolen,0,{30,10,0},true}};
const std::vector<Placement> initial{{80,1,0},{50,2,100},{12,0,0}};
constexpr Population counts{2,1,2,1};

Market::Fleet fleet() {
    Market::Fleet v(4);
    for (std::uint32_t i=0;i<4;++i) {
        v[i].id=v[i].slot=i;
        v[i].price=10+i;
        v[i].kind=i==1 ? VehicleKind::tractor : VehicleKind::lorry;
        v[i].trucker=i!=3;
    }
    return v;
}

void index() {
    assets::Catalog data;
    for (const auto& names:std::vector<std::vector<std::string>>{
         {"node_car_fuel_a","node_car_0804","node_car_000a","old_car_ba_01"},
         {"pos_hidden_0111","pos_parking_au_1","node_car_repair","Node_Car_1400",
          "hidden_car_a","node_stolen_z","node_car_00000","old_car_"}}) {
        formats::Room room;
        for (const auto& n:names)
            room.nodes.push_back({n,{7,9,10},{},n=="Node_Car_1400" ? 1u : 0u});
        formats::Way way;
        way.rooms.push_back(room);
        data.maps.push_back({"",0,way});
    }
    const auto list=assets::parking_sites(data);
    CHECK(list.size()==5 && list.front().node==1 && list.front().district==8 && list.front().enabled);
    CHECK(list[1].kind==K::used && list[1].node==3 && !list[2].enabled && list[2].node==7);
    CHECK(list[3].kind==K::hidden && list[4].kind==K::stolen && list[4].position[2]==10);
}

void population(std::string_view name) {
    auto v=fleet();
    auto m=Market::create(sites,v,42,171,counts).value();
    const auto& a=m.stands();
    if (name=="seed") {
        const auto other=Market::create(sites,v,42,171,counts).value();
        CHECK(a.size()==6 && m.seed()==other.seed());
        std::set<std::uint32_t> used;
        for (std::size_t i=0;i<a.size();++i) {
            const auto& b=other.stands()[i];
            CHECK(a[i].site.enabled && used.insert(a[i].site.node).second);
            CHECK(a[i].site.node==b.site.node && a[i].variant==b.variant && a[i].variant<3);
            CHECK(a[i].refresh==b.refresh && a[i].hire_until==b.hire_until);
        }
    } else if (name=="balance") {
        CHECK(a[0].site.district!=a[1].site.district && a[2].site.kind==K::used);
        CHECK(a[3].site.kind!=a[4].site.kind && a[3].site.kind!=K::market);
        const auto& worker=a.back();
        CHECK(!worker.refresh && worker.hire_until>=171+1200*hz && worker.hire_until<171+2700*hz);
        CHECK(worker.variant==0 && worker.site.kind==K::market);
    } else if (name=="full") {
        CHECK(!Market::create(sites,v,42,0,{3,0,0,1}));
        CHECK(!Market::create(sites,v,42,0,{0,0,3,0}));
        CHECK(!Market::create(sites,v,42,std::numeric_limits<std::uint64_t>::max(),counts));
        v[0].trucker=v[2].trucker=false;
        const auto tractors=Market::create(sites,v,42,0,counts);
        CHECK(tractors && tractors->stands().back().variant==1);
        v[1].trucker=false;
        CHECK(!Market::create(sites,v,42,0,counts));
    } else if (name=="invalid") {
        for (const auto row:{Placement{123,0,0},Placement{45,0,0},Placement{50,99,0},
                            Placement{50,3,0},Placement{90,1,1}})
            CHECK(!Market::place(sites,v,0,{row}));
        CHECK(!Market::place(sites,v,0,{{50,0,0},{50,1,0}}));
        auto more=sites;
        more.push_back(sites[0]);
        CHECK(!Market::place(more,v,0,{}));
        v[1].id=2;
        CHECK(!Market::place(sites,v,0,{}));
    } else CHECK(false);
}

void visit(std::string_view name) {
    auto v=fleet();
    auto m=Market::place(sites,v,0,initial).value();
    if (name=="focus") {
        CHECK(m.nearest({5,0,0},1)->site.node==50);
        CHECK(m.nearest({5.001,0,0},1)->site.node==80);
        CHECK(m.nearest({-12,0,0},1) && !m.nearest({-12.001,0,0},1));
        CHECK(!m.nearest({0,0,13},1) && !m.nearest({},1,-1));
    } else if (name=="deadline") {
        CHECK(m.nearest({},99)->hire_until==100);
        CHECK(m.nearest({},100)->site.node==80 && !m.nearest({},100,9));
        CHECK(m.stands().size()==3 && !m.stands()[1].available(101));
    } else if (name=="remove") {
        CHECK(!m.remove(51) && m.remove(50) && !m.remove(50));
        CHECK(m.nearest({},1)->site.node==80);
    } else if (name=="period") {
        const auto time=m.stands()[0].refresh;
        CHECK(time>=900*hz && time<=1000*hz);
        m.visit(time-1,{3000,0,0});
        CHECK(m.stands()[0].variant==1);
        m.visit(time,{3000,0,0});
        CHECK(m.stands()[0].variant!=1 && m.stands()[0].refresh>time);
        CHECK(m.stands()[1].variant==2 && !m.stands()[1].refresh);
        const auto state=m.seed();
        m.visit(time,{3000,0,0});
        CHECK(state==m.seed());
    } else if (name=="distance") {
        m.visit(1100*hz,{2010,0,0});
        CHECK(m.stands()[0].variant==1);
        m.visit(1101*hz,{2010.01,0,0});
        CHECK(m.stands()[0].variant!=1);
    } else if (name=="reload") {
        m.visit(800*hz,{4000,0,0});
        m.visit(400*hz,{4000,0,0});
        CHECK(m.stands()[0].variant==1 && !m.stands()[1].available(1200*hz));
        m.visit(1200*hz,{4000,0,0});
        CHECK(m.stands()[0].variant!=1);
    } else CHECK(false);
}

void campaign(std::string_view name) {
    const auto v=fleet();
    const DealerCatalog catalog{{},{{0},{1},{2}}};
    auto game=Employment::start(v[0],100000000).value();
    CHECK(game.populate(sites,v,42,counts) && !game.populate(sites,v,42,counts));
    const auto file=game.save({});
    const auto parse=[&](const auto& bytes) {
        return Employment::load({bytes.data(),bytes.size()},{},v,sites);
    };
    CHECK(file[4]==3 && file.size()==140+24*6);
    auto copy=std::get<Employment>(parse(file));
    CHECK(copy.save({})==file);
    if (name=="mixed") {
        const auto& candidate=copy.market()->stands().back();
        const auto point=candidate.site.position;
        CHECK(copy.buy_here(point,catalog,v)==DealStatus::unavailable);
        CHECK(copy.hire_here(point,v,1000000)==HireStatus::no_licence && copy.save({})==file);
        CHECK(copy.hire_here({0,0,100},v,1000000)==HireStatus::unknown);
        CHECK(copy.hire_here(copy.market()->stands()[0].site.position,v,1000000)==HireStatus::unknown);
        CHECK(copy.roster().accounts().size()==1);
    } else if (name=="buy") {
        for (const auto& a:game.market()->stands()) if (!a.hire_until && a.variant) {
            const auto point=a.site.position;
            CHECK(copy.buy_here(point,catalog,v)==DealStatus::bought);
            CHECK(copy.garage()->owned.id==a.variant && copy.market()->stands().size()==5);
            const auto after=std::get<Employment>(parse(copy.save({})));
            CHECK(after.market()->stands().size()==5 && game.market()->stands().size()==6);
            CHECK(after.roster().find(1)->cash==100000000-static_cast<Money>(a.variant)*1000000);
            for (const auto& entry:after.market()->stands()) CHECK(entry.site.node!=a.site.node);
            return;
        }
        CHECK(false);
    } else if (name=="bytes") {
        CHECK(std::holds_alternative<base::Diagnostic>(Employment::load({file.data(),file.size()},{},v)));
        const auto invalid=[&](std::size_t offset,std::uint32_t value) {
            auto bad=file;
            const auto put=[&](std::size_t at,std::uint32_t x) {
                for (unsigned j=0;j<4;++j) bad[at+j]=static_cast<std::uint8_t>(x>>(8*j));
            };
            put(offset,value);
            put(bad.size()-4,session::detail::checksum({bad.data(),bad.size()-4}));
            CHECK(std::holds_alternative<base::Diagnostic>(parse(bad)));
        };
        invalid(132,0xffffffffu);
        invalid(136,45);
        invalid(140,3);
        invalid(144,100);
        invalid(152,0);
        invalid(160,copy.market()->stands().front().site.node);
    } else CHECK(false);
}
} // namespace

static bool run_case(std::string_view name) {
    if (name=="node") index();
    else if (name.substr(0,4)=="new.") population(name.substr(4));
    else if (name.substr(0,6)=="visit.") visit(name.substr(6));
    else campaign(name);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
