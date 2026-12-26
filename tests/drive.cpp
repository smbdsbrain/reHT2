#include "check.hpp"

#include <reht2/session/drive.hpp>
#include <reht2/sim/drive.hpp>

#include <cmath>
#include <limits>
#include <string>
#include <string_view>

using namespace reht2;
using namespace reht2::model;

namespace {

constexpr DriverInput full{Selector::drive, 1000, 0};
constexpr DriverInput reverse{Selector::reverse, 1000, 0};
constexpr DriverInput brake{Selector::neutral, 0, 1000};

bool close(double x, double expected) {
    return std::abs(x - expected) < 1e-9;
}

// Remove quadratic drag only for the closed-form constant-acceleration experiments.
VehicleSpec ideal() {
    auto v = session::synthetic_vehicle();
    v.air_drag_raw = 0;
    return v;
}

DriveState run(DriverInput input, int initial_mm_s, unsigned seconds, TimeProfile time = {}) {
    const auto v = ideal();
    auto s = sim::initial_drive(v, time, initial_mm_s).value();
    for (unsigned i = 0; i < time.denominator * seconds; ++i) {
        CHECK(sim::step_drive(v, time, input, s));
    }
    return s;
}

void acceleration() {
    // F = 250 * 4 * 2 / 0.5 = 4000 N, a = 4 - 0.15 m/s^2.
    for (auto hz : {60u, 120u, 240u}) {
        const auto s = run(full, 0, 2, {1, hz});
        CHECK(s.tick == 2 * hz && s.gear == 2 && s.events == 0);
        CHECK(close(s.speed_m_s, 7.7) && close(s.position_m, 7.7));
        CHECK(close(s.rpm, 7.7 * 8 * 60 / std::acos(-1.0)));
    }
    const auto half = run({Selector::drive, 500, 0}, 0, 1);
    CHECK(close(half.speed_m_s, 1.85) && close(half.position_m, 0.925));
    CHECK(run({Selector::neutral, 1000, 0}, 0, 1).position_m == 0);
}

void coasting() {
    const auto s = run({}, 10000, 2);
    CHECK(s.gear == 1 && close(s.speed_m_s, 9.7) && close(s.position_m, 19.7));
    CHECK(s.rpm == 720);
    const auto back = run({}, -10000, 2);
    CHECK(close(back.speed_m_s, -9.7) && close(back.position_m, -19.7));
    const auto v = session::synthetic_vehicle();
    auto drag = sim::initial_drive(v, {}, 20000).value();
    CHECK(sim::step_drive(v, {}, {}, drag));
    // At 20 m/s the 0.5 * v^2 air load is 200 N.
    CHECK(close(drag.speed_m_s, 20.0 - 0.35 / 120));
    CHECK(run({}, 100, 2).speed_m_s == 0);
}

void braking() {
    const auto v = ideal();
    auto s = sim::initial_drive(v, {}, 10000).value();
    // t_stop = 10 / 6.15, tick ceil(t_stop * 120) = 196.
    for (unsigned i = 1; i <= 240; ++i) {
        CHECK(sim::step_drive(v, {}, brake, s));
        CHECK(i < 196 ? s.speed_m_s > 0 : s.speed_m_s == 0);
        CHECK((s.events == stopped) == (i == 196));
    }
    CHECK(close(s.position_m, 100.0 / 12.3));
    CHECK(close(run(brake, -10000, 2).position_m, -100.0 / 12.3));
    CHECK(run({Selector::drive, 1000, 1000}, 0, 2).position_m == 0);
    CHECK(close(run({Selector::drive, 1000, 500}, 10000, 1).speed_m_s, 6.85));
}

void reversing() {
    const auto s = run(reverse, 0, 1);
    CHECK(s.gear == 0 && close(s.speed_m_s, -2.85) && close(s.position_m, -1.425));
    const auto v = ideal();
    auto moving = sim::initial_drive(v, {}, 10).value();
    CHECK(sim::step_drive(v, {}, reverse, moving));
    CHECK(moving.gear == 1 && moving.speed_m_s > 0);
    for (int i = 0; i < 10 && moving.speed_m_s > 0; ++i) CHECK(sim::step_drive(v, {}, reverse, moving));
    CHECK(moving.speed_m_s == 0 && moving.events == stopped);
    CHECK(sim::step_drive(v, {}, reverse, moving));
    CHECK(moving.gear == 0 && moving.events == (shifted | started) && moving.speed_m_s < 0);
    CHECK(sim::step_drive(v, {}, full, moving));
    CHECK(moving.gear == 1 && moving.speed_m_s < 0);
}

void thresholds() {
    auto v = ideal();
    v.ratios[5] = 0.75f; // Nonzero, outside the inclusive upper bound.
    const auto gear_after = [&](unsigned gear, double speed) {
        auto s = sim::initial_drive(v, {}, 0).value();
        s.gear = gear;
        s.speed_m_s = speed;
        CHECK(sim::step_drive(v, {}, full, s));
        CHECK((s.gear != gear) == ((s.events & shifted) != 0));
        return s.gear;
    };
    for (unsigned gear : {2u, 3u}) {
        const double lower = 30.0 * std::acos(-1.0) / (gear == 2 ? 8.0 : 4.0);
        const double upper = 1.5 * lower;
        CHECK(gear_after(gear, std::nextafter(upper, 0.0)) == gear);
        CHECK(gear_after(gear, upper) == gear + 1);
        CHECK(gear_after(gear, std::nextafter(upper, 100.0)) == gear + 1);
        CHECK(gear_after(gear + 1, std::nextafter(lower, 100.0)) == gear + 1);
        CHECK(gear_after(gear + 1, lower) == gear);
        CHECK(gear_after(gear + 1, std::nextafter(lower, 0.0)) == gear);
    }
    CHECK(gear_after(4, 95) == 4);
    CHECK(gear_after(1, 50) == 4);
}

void validation() {
    auto v = ideal();
    const auto valid = v;
    const auto invalid = [&](auto& field, auto bad) {
        const auto old = field;
        field = bad;
        CHECK(!sim::initial_drive(v, {}, 0));
        field = old;
    };
    invalid(v.wheel_radius_m, 0.f);
    invalid(v.mass_kg, -1.f);
    invalid(v.air_drag_raw, std::numeric_limits<float>::quiet_NaN());
    invalid(v.final_drive, std::numeric_limits<float>::infinity());
    invalid(v.num_gear_raw, 15u);
    invalid(v.num_gear_raw, 1u);
    invalid(v.ratios[1], 0.125f);
    invalid(v.ratios[0], 3.f);
    invalid(v.ratios[2], 0.f);
    invalid(v.ratios[3], 5.f);
    invalid(v.trailer_type_raw, 1u);
    invalid(v.peak_rev_s, 0.f);
    CHECK(!sim::initial_drive(v, {0, 120}, 0));
    CHECK(!sim::initial_drive(v, {1, 0}, 0));
    CHECK(!sim::initial_drive(v, {}, -100001));
    auto s = sim::initial_drive(valid, {}, 0).value();
    CHECK(sim::step_drive(v, {}, full, s));
    const auto before = s;
    CHECK(!sim::step_drive(v, {}, {Selector::drive, 1001, 0}, s));
    CHECK(!sim::step_drive(v, {}, {Selector::reverse, 0, 1001}, s));
    CHECK(!sim::step_drive(v, {}, {static_cast<Selector>(9), 1, 0}, s));
    CHECK(!sim::step_drive(v, {1, 30}, full, s));
    CHECK(s.tick == before.tick && s.gear == before.gear && s.rpm == before.rpm);
    CHECK(s.position_m == before.position_m && s.speed_m_s == before.speed_m_s && s.events == before.events);
    s.tick = UINT64_MAX;
    CHECK(!sim::step_drive(v, {}, full, s));
    s = before;
    s.speed_m_s = std::numeric_limits<double>::quiet_NaN();
    CHECK(!sim::step_drive(v, {}, full, s));
    s = before;
    s.gear = 15;
    CHECK(!sim::step_drive(v, {}, full, s));
}

void keys() {
    using namespace session;
    KeyPedals ordinary, full_gas;
    for (unsigned i=0;i<24;++i) {
        CHECK(ordinary.step(DriveKey::up,0).selector==Selector::neutral);
        CHECK(!full_gas.step(DriveKey::kickdown,0).throttle);
    }
    for (unsigned i=0;i<240;++i) {
        const auto up=ordinary.step(DriveKey::up,4);
        const auto ctrl=full_gas.step(DriveKey::kickdown,4);
        CHECK(ctrl.throttle>up.throttle && !ctrl.brake && !up.brake);
    }
    CHECK(ordinary.step(DriveKey::up,4).throttle==650);
    CHECK(full_gas.step(DriveKey::kickdown,4).throttle==1000);
    for (unsigned i=0;i<150;++i) {
        const auto b=ordinary.step(DriveKey::down,0);
        CHECK(!b.throttle && b.selector==Selector::neutral);
        if (i>14) CHECK(b.brake);
    }
    CHECK(!ordinary.step(DriveKey::release,0).brake);
    const std::string header="REHT2-DRIVE 1\nprofile keys-v1 1 120\nvehicle synthetic-v1\nspeed_mm_s 0";
    const auto launch=[&](const std::string& payload) {
        auto p=parse_drive(header+payload+"\n200 Up\n");
        CHECK(std::holds_alternative<DriveReplay>(p));
        auto session=DriveSession::create(std::get<DriveReplay>(p),synthetic_vehicle());
        CHECK(session);
        while (!session->done()) CHECK(session->advance());
        return session->state().position_m;
    };
    CHECK(launch("")>launch(" payload_kg 1713"));
    auto zil=synthetic_vehicle();
    zil.slot=21;
    zil.mass_kg=5100;
    auto loaded=KeyPedals::for_load(zil,1713), empty=KeyPedals::for_load(zil,0);
    for (unsigned i=0;i<14;++i) CHECK(!loaded.step(DriveKey::up,0).throttle);
    CHECK(loaded.step(DriveKey::up,0).throttle);
    for (unsigned i=0;i<170;++i) {
        (void)loaded.step(DriveKey::up,4);
        (void)empty.step(DriveKey::up,4);
    }
    CHECK(loaded.step(DriveKey::up,4).throttle==850);
    CHECK(empty.step(DriveKey::up,4).throttle==650);
    CHECK(loaded.step(DriveKey::up,8).throttle==650);
    for (unsigned i=0;i<31;++i) CHECK(!loaded.step(DriveKey::down,4).brake);
    CHECK(loaded.step(DriveKey::down,4).brake==45);
    for (unsigned i=0;i<80;++i) (void)loaded.step(DriveKey::down,4);
    CHECK(loaded.step(DriveKey::down,4).brake==980);
    CHECK(!loaded.step(DriveKey::release,0).brake);
    CHECK(!loaded.step(DriveKey::down,0).brake);
    auto rolling=KeyPedals::for_load(zil,1713);
    (void)rolling.step(DriveKey::up,4);
    for (unsigned i=0;i<100;++i) CHECK(!rolling.step(DriveKey::release,4).brake);
    for (unsigned i=0;i<19;++i) CHECK(!rolling.step(DriveKey::down,4).brake);
    CHECK(rolling.step(DriveKey::down,4).brake==45);
    CHECK(std::holds_alternative<ReplayError>(parse_drive(header+" payload_kg 8001\n3 Up\n")));
    auto parsed=parse_drive("REHT2-DRIVE 1\nprofile keys-v1 1 120\nvehicle synthetic-v1\n"
                            "speed_mm_s 0\n30 Release\n180 Up\n180 Ctrl+Up\n720 Down\n");
    CHECK(std::holds_alternative<DriveReplay>(parsed));
    auto run=DriveSession::create(std::get<DriveReplay>(parsed),synthetic_vehicle());
    CHECK(run);
    while (!run->done()) {
        CHECK(run->advance());
        CHECK(run->state().speed_m_s>=0);
    }
    CHECK(run->state().speed_m_s==0);
    CHECK(std::holds_alternative<ReplayError>(parse_drive(
        "REHT2-DRIVE 1\nprofile keys-v1 1 120\nvehicle synthetic-v1\nspeed_mm_s 0\n3 D 1000 0\n")));
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    const std::string_view test(argv[1]);
    if (test == "acceleration") acceleration();
    else if (test == "keys") keys();
    else if (test == "coasting") coasting();
    else if (test == "braking") braking();
    else if (test == "reverse") reversing();
    else if (test == "thresholds") thresholds();
    else if (test == "validation") validation();
    else CHECK(false);
}
