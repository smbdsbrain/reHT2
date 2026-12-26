#include "check.hpp"

#include <reht2/session/drive.hpp>
#include <reht2/session/trip.hpp>
#include <reht2/sim/trip.hpp>

#include <cmath>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace session;

Zone strip(double a, double b, double slope = 0) {
    const RoadPoint p{a,-50,a*slope}, q{a,50,a*slope}, r{b,-50,b*slope}, t{b,50,b*slope};
    Zone zone;
    zone.floor = {{p,r,q},{t,q,r}};
    return zone;
}

Passage straight(double slope = 0) {
    Passage road{};
    road.seam = 100;
    road.zones[0] = strip(-100,100,slope);
    return road;
}

VehicleSpec test_spec() {
    auto v = synthetic_vehicle();
    v.air_drag_raw = 0;
    return v;
}

Trip start(Passage road, int speed = 0, double drop = 0) {
    return Trip::create(test_spec(),std::move(road),{0,0,0,0,drop,speed}).value();
}

void run(Trip& trip, int n, TripInput input = {}) {
    for (int i=0;i<n;++i) CHECK(trip.step(input) == Step::advanced);
}

void near(double actual, double expected, double tolerance = 1e-8) {
    CHECK(std::abs(actual-expected) < tolerance);
}

void flat() {
    auto trip = start(straight());
    run(trip,240,{{Selector::drive,1000,0}});
    const auto& s = trip.state();
    near(s.x,7.7);
    near(s.drive.speed_m_s,7.7);
    near(s.z,.88);
    near(s.y,0);
    CHECK(s.contacts == 4 && s.region == 0);
    const auto last = s;
    CHECK(trip.step({{},1001}) == Step::invalid);
    CHECK(s.drive.tick == last.drive.tick && s.x == last.x);
    run(trip,151,{{Selector::drive,0,1000}});
    near(s.drive.speed_m_s,0);
    near(s.x-last.x,7.7*7.7/(2*6.15));
    CHECK((s.events & stopped) && s.drive.tick == 391);
    CHECK(trip.previous().drive.speed_m_s > 0);
    CHECK(trip.reset({0,0,0,0,0,0}) && trip.state().drive.tick == 0);
}

void turn() {
    auto trip = start(straight(),10000);
    run(trip,120,{{},20});
    const auto& s = trip.state();
    const double radius = 3.1/std::tan(.0096);
    near(s.yaw,9.925/radius);
    near(s.x,radius*std::sin(s.yaw),1e-6);
    near(s.y,radius*(1-std::cos(s.yaw)),1e-6);
    near(s.drive.speed_m_s,9.85);
    near(s.roll,0);
    CHECK(s.contacts == 4);
}

void slope() {
    auto road = straight(.04);
    near(sim::height(road,6,2).value(),.24);
    CHECK(!sim::height(road,6,51));
    auto trip = start(road,10000);
    run(trip,360);
    const auto& s = trip.state();
    CHECK(s.contacts == 4 && s.z > 1.8 && s.z < 2.1);
    near(s.pitch,.04,1e-4);
    near(s.roll,0);
    near(s.drive.speed_m_s,10-3*(.15+9.81*std::sin(.04)),.1);
    auto downhill = start(straight(-.04),10000);
    run(downhill,360);
    CHECK(downhill.state().drive.speed_m_s > 10 && downhill.state().pitch < 0);
}

void gap() {
    auto drop = start(straight(),0,1);
    run(drop,51,{{Selector::drive,1000,0}});
    const auto& s = drop.state();
    CHECK(!s.contacts);
    near(s.drive.speed_m_s,0);
    near(s.z,1.88-9.81*51*52/(2*120*120));
    run(drop,1);
    CHECK((s.events & landed) && s.contacts == 4);
    run(drop,360);
    near(s.z,.88,1e-5);
    auto road = straight();
    road.zones[0] = strip(-100,7);
    for (auto face : strip(11,100).floor) road.zones[0]->floor.push_back(face);
    auto trip = start(std::move(road),14000);
    unsigned lost = 0, restored = 0;
    for (unsigned i=1;i<=360;++i) {
        run(trip,1);
        if (trip.state().events & airborne) lost = i;
        if (trip.state().events & landed) restored = i;
    }
    CHECK(lost && restored > lost && trip.state().contacts == 4);
    near(trip.state().z,.88,.001);
}

void wall() {
    auto road = straight();
    road.zones[0]->walls.push_back({RoadPoint{7,-4,0},RoadPoint{7,4,0}});
    auto trip = start(road,60000);
    unsigned impacts = 0;
    for (int i=0;i<80;++i) {
        run(trip,1,{{Selector::drive,1000,0}});
        if (trip.state().events & impact) ++impacts;
    }
    CHECK(impacts == 1 && trip.state().x <= 4.4 && trip.state().x > 3.89);
    CHECK(trip.state().drive.speed_m_s == 0);
    run(trip,120,{{Selector::reverse,1000,0}});
    CHECK(trip.state().drive.speed_m_s < 0 && trip.state().x < 3.8);
}

void seam() {
    auto road = straight();
    road.seam = 8;
    road.zones[0] = strip(-100,8);
    auto delayed = start(road,8000);
    road.zones[1] = strip(8,100);
    auto ready = start(road,8000);
    unsigned crossings = 0;
    for (int i=0;i<240;++i) {
        if (auto id = delayed.missing()) {
            const auto before = delayed.state();
            CHECK(*id == 1);
            for (int k=0;k<200;++k) CHECK(delayed.step({}) == Step::waiting);
            CHECK(before.drive.tick == delayed.state().drive.tick && before.x == delayed.state().x);
            CHECK(!delayed.install(*id,strip(8,100,.5)));
            CHECK(delayed.install(*id,strip(8,100)));
            CHECK(!delayed.install(*id,strip(8,100)));
        }
        run(ready,1);
        run(delayed,1);
        const auto& a = ready.state();
        const auto& b = delayed.state();
        CHECK(a.x == b.x && a.z == b.z && a.events == b.events && b.contacts == 4);
        if (a.events & crossed) ++crossings;
    }
    CHECK(crossings == 1 && delayed.resident() == ready.resident());
}

void controls() {
    TripControls input;
    input.keyboard({{Selector::drive,1000,0},-200,true});
    input.controller(true,{{Selector::reverse,500,0},300});
    CHECK(input.sample().steer == -200 && input.sample().horn);
    input.focus(false);
    input.keyboard({{Selector::drive,1000,0}});
    CHECK(!input.sample().pedals.throttle && !input.sample().horn && !input.sample().steer);
    input.focus(true);
    CHECK(!input.sample().pedals.throttle);
    input.controller(true,{{Selector::reverse,500,0},300});
    CHECK(input.sample().steer == 300 && input.sample().pedals.throttle == 500);
    input.controller(false);
    CHECK(!input.sample().steer && !input.sample().pedals.throttle);
    input.keyboard({{Selector::drive,0,0}});
    CHECK(input.sample().pedals.selector == Selector::drive);
    input.controller(true,{{Selector::reverse,500,0}});
    CHECK(input.sample().pedals.selector == Selector::reverse);
    input.controller(false);
    CHECK(input.sample().pedals.selector == Selector::drive && !input.sample().pedals.throttle);
    input.keyboard({{Selector::reverse,0,0}});
    input.controller(true,{{Selector::drive,0,0},300});
    CHECK(input.sample().pedals.selector == Selector::reverse && input.sample().steer == 300);
}
} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string_view test(argv[1]);
    if (test == "flat") flat();
    else if (test == "turn") turn();
    else if (test == "slope") slope();
    else if (test == "gap") gap();
    else if (test == "wall") wall();
    else if (test == "seam") seam();
    else if (test == "controls") controls();
    else CHECK(false);
}
