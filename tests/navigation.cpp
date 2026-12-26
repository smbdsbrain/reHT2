#include "atomic.hpp"
#include "check.hpp"
#include <reht2/assets/itinerary.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/sim/navigation.hpp>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using sim::navigate;

template<class T> T ok(base::Result<T> input) {
    CHECK(std::holds_alternative<T>(input));
    return std::get<T>(std::move(input));
}

const Location a{0,0,0},b{500,0,0},c{1000,0,0},x{500,4,0},y{0,4,0};

formats::Segment road(Location first,Location last,unsigned flags=0,unsigned kind=1) {
    formats::Segment s{};
    s.flags=flags;
    s.lanes=kind;
    s.points={first,last};
    return s;
}

assets::Catalog map() {
    // Divided road. The return lane runs west. Only the junction at
    // the western end allows a vehicle to rejoin the eastbound lane.
    formats::Room gates{"base",{},{}};
    gates.nodes={{"node_store_0100",a,{},0},{"node_store_0200",c,{},0}};
    gates.segments={road(y,a),road(a,b,4),road(x,y,4)};
    formats::Room through{"through",{},{road(b,c)}};
    formats::Room bypass{"bypass",{},{road(b,{500,-200,0}),road({500,-200,0},c)}};
    assets::Catalog catalog{};
    catalog.dataset_id=8;
    catalog.maps.push_back({"scene",1,{"zx",{gates,through,bypass},{}}});
    return catalog;
}

void branch_test(std::string_view name,session::Delivery& g,VehicleSpec v,RoadField& field) {
    sim::Entrant car{v,3};
    car.reentry=sim::retrace(field,{400,-20,0,3.14159});
    CHECK(car.reentry);
    const auto& route=g.route();
    const auto& goods=*g.order().bill->product;
    const auto prepare=[&](sim::Race& world,std::vector<sim::Entrant> grid,unsigned end) {
        return world.prepare(route,goods,g.shipment(),{},std::move(grid),{},end);
    };
    if (name=="mixed") {
        sim::Race other,invalid,overlap;
        CHECK(!prepare(overlap,{car,car},g.deadline()));
        car.point=a;
        CHECK(!prepare(other,{car},g.deadline()));
        car.point.reset();
        car.reentry->road.dataset++;
        CHECK(!prepare(invalid,{car},g.deadline()));
        return;
    }
    sim::Race world;
    if (name=="divider") {
        CHECK(world.prepare(route,goods,g.shipment(),{{{260,5,0},{320,5,0}}},{car},{},g.deadline()));
        const auto& r=world.drivers().front();
        bool passed=false;
        for (unsigned t=1;t<=g.deadline() && r.cab.x>220.;++t) {
            const auto prior=r.cab;
            CHECK(world.step(route,t,nullptr));
            CHECK(std::abs(prior.y-r.cab.y)<.05);
            if (r.cab.x<320. && r.cab.x>260.) {
                CHECK(r.cab.y<=2.9);
                passed=true;
            }
        }
        CHECK(passed && r.cab.x<=220. && r.cab.y==4. && r.integrity==1.);
        return;
    }
    if (name=="separate") {
        // Both local odometers start near zero. The eastbound cab on
        // the other road must not brake the westbound truck.
        sim::Race solo;
        CHECK(prepare(solo,{car},g.deadline()));
        CHECK(prepare(world,{car,{v,3,Location{10,0,0}}},g.deadline()));
        for (unsigned t=1;t<=5*hz;++t) {
            CHECK(solo.step(route,t,nullptr) && world.step(route,t,nullptr));
            CHECK(solo.drivers()[0].drive.position_m==world.drivers()[0].drive.position_m);
        }
        CHECK(world.drivers()[0].drive.speed_m_s>3.);
        return;
    }
    const auto end=name=="expired" ? 5*hz : g.deadline();
    CHECK(prepare(world,{car},end));
    const auto& r=world.drivers().front();
    CHECK(r.approach && r.on_branch() && r.initial_m==-404. && r.station_m()==r.initial_m);
    CHECK(world.place(3,0,false)==1 && r.cab.x==400. && r.cab.y==4.);
    bool west=false,turn=false,east=false;
    for (unsigned t=1;t<=end && !world.complete();++t) {
        const auto p=r.cab;
        const auto station=r.station_m();
        CHECK(world.step(route,t,nullptr));
        CHECK(r.station_m()>=station && r.station_m()-station<.5);
        CHECK(std::hypot(r.cab.x-p.x,r.cab.y-p.y)<.5);
        CHECK(!r.transaction_micro);
        world.settle(false,42);
        if (t<3) CHECK(r.station_m()==r.initial_m && !r.running(t));
        if (r.on_branch() && r.cab.x<350. && r.cab.y==4.) west=true;
        if (west && r.on_branch() && r.cab.x<1. && r.cab.y<1.) turn=true;
        if (turn && !r.on_branch() && r.cab.x>60.) east=true;
        if (t==r.approach->joined) {
            CHECK(turn && !r.on_branch() && r.drive.position_m==r.station_m());
            CHECK(station<40. && r.station_m()>=40. && world.place(t,30000,false)==2);
            if (name=="merge") return;
        }
    }
    if (name=="expired") {
        CHECK(r.retired==end && !r.finish && r.on_branch() && !r.transaction_micro && !world.first_delivery());
    } else {
        CHECK(name=="arrival" && east && r.approach->joined<r.finish && !r.retired);
        CHECK(world.first_delivery()->driver==1 && r.transaction_micro>0 && r.cab.x>=992.5);
        const auto amount=r.transaction_micro;
        world.settle(false,42);
        CHECK(r.transaction_micro==amount && world.first_delivery()->tick==r.finish);
    }
}

void driving(std::string_view name,assets::Catalog& data) {
    auto v=session::synthetic_vehicle();
    v.capacity={1000,10};
    v.body=Body::truck;
    Order o;
    o.from="0100";
    o.to="0200";
    o.bill=Waybill{"ITEM",v.slot,0,1000000000,40000000000ull,0,0,
                   Product{"ITEM",0,Body::truck,5,.25,100,.8,.75}};
    auto route=ok(assets::plan(data,o,1));
    route.receiver=ReceivingArea{c,1,0,7.5,2,2,200};
    auto g=ok(session::Delivery::create(o,route,v));
    auto field=ok(assets::road_field(data,o.to));
    if (name!="binding" && name!="ledger" && name!="divided") {
        branch_test(name,g,v,field);
        return;
    }
    CHECK(!g.navigating() && !g.enable_navigation(field));
    CHECK(g.enable_race({},{{v,1,Location{350,0,0}}}));
    if (name=="binding") {
        auto wrong=field;
        ++wrong.dataset;
        CHECK(!g.enable_navigation(wrong));
        CHECK(!g.enable_navigation(ok(assets::road_field(data,"0100"))));
        CHECK(!g.enable_navigation(ok(assets::road_field(data,o.to,"through"))));
        wrong=field;
        wrong.goal[2]+=10;
        CHECK(!g.enable_navigation(wrong));
        return;
    }
    CHECK(g.enable_navigation(field) && !g.enable_navigation(field));
    CHECK(g.guidance()->remaining_mm==1000000 && g.place()==1);
    g.step(DepotAction::load);
    CHECK(g.place()==2 && g.race()->drivers()[0].running(1));
    if (name=="ledger") {
        const auto fee=g.fee();
        while (!g.finished()) g.step();
        CHECK(g.success() && g.guidance()->direct && g.place()==2);
        CHECK(g.finish_race() && g.place()==2 && g.paid_cents()<fee);
    } else {
        CHECK(name=="divided");
        // Move east of the start and steer towards the other carriageway.
        while (g.progress()<60000 && !g.finished()) g.step(DepotAction::none,session::DriveKey::up);
        const auto before=g.guidance()->cost_mm;
        for (unsigned i=0;i<2*hz && !g.finished() && g.position()[1]<2.5;++i)
            g.step(DepotAction::none,session::DriveKey::up,Turn::left);
        CHECK(!g.finished() && g.position()[1]>=2.5 && g.guidance()->exit==y);
        CHECK(g.guidance()->cost_mm>1000000 && before<1000000 && g.progress()>=60000);
    }
}
} // namespace

static bool run_case(std::string_view name) {
    if (name=="order") {
        sim::RoadRank rank(100000);
        CHECK(rank.place(0)==1);
        rank.opponent(120000);
        rank.opponent(25000);
        rank.opponent(180000);
        CHECK(rank.place(0,4)==2 && rank.place(3)==5);
        return true;
    }
    if (name=="gap") {
        for (const int delta:{-12001,-12000,-1,0,1,12000,12001}) {
            sim::RoadRank rank(100000);
            rank.opponent(100000+delta);
            CHECK(rank.place(0)==(delta<=0 ? 2u : 1u));
            CHECK(rank.place(0,1)==(delta < -12000 ? 2u : 1u));
            CHECK(rank.place(0,2)==(delta > 12000 ? 1u : 2u));
        }
        return true;
    }
    if (name=="field") {
        sim::RoadRank rank(500000);
        rank.opponent(510000);
        CHECK(rank.place(2,1)==3 && rank.place(2,6)==4);
        CHECK(rank.place(0,5)==2);
        CHECK(sim::RoadRank(0).place(5,1)==6);
        return true;
    }
    if (name=="group") {
        sim::RoadRank normal(500000),reversed(500000);
        for (const int d:{500,510000,600000}) normal.opponent(d);
        for (const int d:{600000,510000,500}) reversed.opponent(d);
        CHECK(normal.place(0)==2 && reversed.place(0)==2);
        CHECK(normal.place(0,3)==3 && reversed.place(0,3)==3);
        return true;
    }
    auto data=map();
    auto& rooms=data.maps[0].way.rooms;
    auto& main=rooms[0].segments;
    if (name=="binding" || name=="ledger" || name=="divided" || name=="mixed" ||
        name=="divider" || name=="separate" || name=="expired" || name=="merge" || name=="arrival") {
        driving(name,data);
        return true;
    }
    if (name=="unknown") {
        CHECK(std::holds_alternative<base::Diagnostic>(assets::road_field(data,"0300")));
        CHECK(std::holds_alternative<base::Diagnostic>(assets::road_field(data,"0200","bogus")));
        main.back().points.pop_back();
        CHECK(std::holds_alternative<base::Diagnostic>(assets::road_field(data,"0200")));
        return true;
    }
    if (name=="reverse") main[1]=road(b,a,8);
    if (name=="weight" || name=="weighted") main[1].lanes=2;
    if (name=="bridge") {
        main.push_back(road({0,0,10},{500,0,10}));
        main.push_back(road({500,0,10},b));
    }
    if (name=="isolated") main.push_back(road({0,1,0},{500,1,0}));
    if (name=="curve") {
        main[1].flags|=1;
        main[1].points={a,{0,-100,0},{500,-100,0},b};
    }
    auto field=ok(assets::road_field(data,"0200",name=="closure" ? "through" : ""));
    if (name=="shoulder") {
        const auto east=sim::retrace(field,{400,-20,0,0});
        const auto west=sim::retrace(field,{400,-20,0,3.14159});
        CHECK(east && west);
        CHECK(east->road.length()==600000 && west->road.length()==1404000);
        CHECK(west->road.marks.front().xyz==Location({400,4,0}) && west->road.marks.back().xyz==c);
        CHECK(west->road.marks[1].xyz==y && west->road.marks[2].xyz==a);
        CHECK(west->guide.exit==y && west->guide.offset_mm==24000 && west->road.legs.size()==4);
        CHECK(west->road.dataset==field.dataset && west->road.to==field.to);
    } else if (name=="acquire") {
        CHECK(!sim::retrace(field,{250,-50.001,0,0}));
        CHECK(sim::retrace(field,{250,-50.,0,0}));
        CHECK(!sim::retrace(field,{250,0,5,0}));
        CHECK(!sim::retrace(field,{250,0,0,std::numeric_limits<double>::quiet_NaN()}));
        CHECK(!sim::retrace(field,{1000,0,0,0}));
    } else if (name=="broken") {
        for (auto& link:field.links) if (link.marks.front().xyz==a) link.back.then=RoadLink::Hop{999,true};
        CHECK(!sim::retrace(field,{250,0,0,0}));
    } else if (name=="loop") {
        // Traversable geometry that never terminates. The second link
        // folds back to the start of the first.
        RoadField cycle{field.dataset,field.to,"",field.goal,{}};
        for (auto link:field.links) if (link.marks.front().xyz==a) {
            link.back.then=RoadLink::Hop{1,true};
            cycle.links.push_back(link);
            std::swap(link.marks.front().xyz,link.marks.back().xyz);
            link.back.then=RoadLink::Hop{0,true};
            cycle.links.push_back(link);
        }
        CHECK(cycle.links.size()==2 && !sim::retrace(cycle,{250,0,0,0}));
    } else if (name=="turn") {
        auto alt=ok(assets::road_field(data,"0200","through"));
        auto path=sim::retrace(alt,{400,0,0,0});
        CHECK(path && path->road.length()==838516 && path->road.closed=="through");
        CHECK(path->road.legs.size()==3 && path->road.legs[1].room=="bypass");
        CHECK(path->road.marks[2].xyz[1]==-200.);
    } else if (name=="index") {
        CHECK(!field.cells.empty());
        auto plain=field;
        plain.cells.clear();
        for (int i=-14;i<=1030;i+=7) for (int j=-221;j<22;j+=6) {
            const Location p{double(i),double(j),0.};
            const auto fast=navigate(field,p),slow=navigate(plain,p);
            CHECK(bool(fast)==bool(slow));
            if (fast) CHECK(fast->cost_mm==slow->cost_mm && fast->remaining_mm==slow->remaining_mm &&
                            fast->offset_mm==slow->offset_mm && fast->exit==slow->exit && fast->next==slow->next);
        }
    } else if (name=="large") {
        main.push_back(road({-60000,-60000,0},a));
        auto huge=ok(assets::road_field(data,"0200"));
        CHECK(huge.cells.empty() && navigate(huge,{-64,-64,0})->exit==a);
    } else if (name=="lane" || name=="reverse") {
        auto east=navigate(field,{400,0,0}),west=navigate(field,{400,4,0});
        CHECK(east && east->exit==b && east->next==c && east->cost_mm==600000);
        CHECK(west && west->exit==y && west->next==a && west->cost_mm==1404000);
        CHECK(!east->direct && !west->offset_mm && west->cost_mm==west->remaining_mm);
    } else if (name=="weighted") {
        const auto r=sim::retrace(field,{100,0,0,0});
        CHECK(r && r->guide.cost_mm==1100000 && r->road.length()==900000);
    } else if (name=="weight") CHECK(navigate(field,{100,0,0})->cost_mm==1100000);
    else if (name=="bridge") {
        CHECK(navigate(field,{400,0,9})->cost_mm==610000);
        CHECK(navigate(field,{400,0,1})->cost_mm==600000);
    } else if (name=="isolated") {
        CHECK(!navigate(field,{450,1,0}) && navigate(field,{450,0,0}));
    } else if (name=="curve") {
        auto mid=navigate(field,{250,-75,0});
        CHECK(mid && mid->exit==b && mid->offset_mm==0 && mid->cost_mm>750000 && mid->cost_mm<800000);
        CHECK(navigate(field,{250,0,0})->exit==y);
        CHECK(!navigate(field,{250,-20,0}));
    } else if (name=="closure") {
        const auto start=navigate(field,{10,0,0});
        CHECK(start && start->cost_mm==1228516 && start->next[1]==-200);
        CHECK(!navigate(field,{800,0,0}));
    } else if (name=="range") {
        CHECK(navigate(field,{250,-12,0})->offset_mm==12000);
        CHECK(!navigate(field,{250,-12.001,0}));
        CHECK(!navigate(field,{0,std::numeric_limits<double>::quiet_NaN(),0}));
        CHECK(!navigate(field,{-1e50,0,0}));
    } else if (name=="direct") {
        CHECK(!navigate(field,{899.999,0,0})->direct);
        CHECK(navigate(field,{900,0,0})->direct);
        const auto end=navigate(field,{970,1,0});
        CHECK(end && end->cost_mm==30000 && end->remaining_mm==30017 && end->direct);
        CHECK(!navigate(field,c)->remaining_mm);
    } else CHECK(false);
    return true;
}

int main(int argc,char** argv) {
    return atomic_main(argc,argv,run_case);
}
