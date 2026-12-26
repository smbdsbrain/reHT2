#include "check.hpp"

#include <reht2/session/drive.hpp>

#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

using namespace reht2;
using namespace reht2::session;

namespace {

using model::DriveState;

void parser_tests() {
    const std::string prefix = "REHT2-DRIVE 1\r\nprofile flat-v1 1 120\n";
    const std::string head = prefix + "vehicle synthetic-v1\nspeed_mm_s 0\n";
    const auto bad = [](const std::string& text, std::size_t line) {
        const auto result = parse_drive(text);
        CHECK(std::holds_alternative<ReplayError>(result));
        CHECK(std::get<ReplayError>(result).line == line);
    };
    bad("", 1);
    bad("REHT2-DRIVE 2", 1);
    bad("REHT2-DRIVE 1\nprofile flat-v1 1 0\n", 2);
    bad("REHT2-DRIVE 1\nprofile flat-v2 1 120\n", 2);
    bad(prefix + "vehicle steam", 3);
    bad(prefix + "vehicle tech2416-way1 0 0", 3);
    bad(prefix + "vehicle synthetic-v1\nspeed_mm_s 100001", 4);
    bad(head, 5);
    for (const char* command : {"0 D 1 0", "-1 R 0 0", "1000001 D 0 1", "1 D -1 0",
                                "1 D 1001 0", "1 X 0 0", "1 N 0 1001", "1 R 0 NaN",
                                "23 R", "1 N 0 0 other", "1 D 0 4294967296"}) {
        bad(head + command, 5);
    }
    bad(head + "1000000 D 0 0\n1 R 0 0", 6);
    bad(std::string(65537, 'x'), 1);
    const auto good = std::get<DriveReplay>(parse_drive(
        prefix + "vehicle tech2416-way1 aabbccdd00112233 7\nspeed_mm_s -10\n1\tN 0 0 # end"));
    CHECK(!good.synthetic && good.slot == 7 && good.tech_key == 0xaabbccdd00112233ULL);
    CHECK(good.runs.size() == 1 && good.speed_mm_s == -10);
    CHECK(!DriveSession::create(good, synthetic_vehicle()));
    auto broken = std::get<DriveReplay>(parse_drive(head + "1 D 500 0"));
    broken.runs[0].ticks = 0;
    CHECK(!DriveSession::create(broken, synthetic_vehicle()));
}

void clock_tests() {
    FrameClock clock({});
    CHECK(clock.advance(8333333, 5).value() == 0);
    CHECK(clock.advance(1, 5).value() == 1);
    CHECK(clock.advance(991666666, 8).value() == 8);
    CHECK(clock.pending() == 111);
    CHECK(clock.advance(0, 111).value() == 111 && !clock.pending());
    CHECK(clock.advance(1000000000, 0).value() == 0 && clock.pending() == 120);
    CHECK(clock.advance(0, 120).value() == 120);
    FrameClock high({1, 240});
    CHECK(high.advance(UINT64_MAX, UINT64_MAX).value() == 4427218577690ULL);
    FrameClock invalid({1, 0});
    CHECK(!invalid.advance(1000, 1));
}

bool equal(const DriveState& a, const DriveState& b) {
    return a.tick == b.tick && a.gear == b.gear && a.events == b.events &&
           a.position_m == b.position_m && a.speed_m_s == b.speed_m_s && a.rpm == b.rpm;
}

void reference(const std::vector<DriveState>& rows) {
    // Decimal results from drive_reference.py, calculated without calling the engine.
    struct Event { unsigned tick, gear, flags; };
    constexpr Event events[] = {{1,2,3}, {642,3,1}, {3081,4,1}, {6208,3,1},
                                {7365,2,1}, {7593,2,4}, {8101,0,3}, {9697,0,4}};
    std::size_t next = 0;
    unsigned gear = 1;
    for (const auto& s : rows) {
        unsigned flags = 0;
        if (next < std::size(events) && s.tick == events[next].tick) {
            gear = events[next].gear;
            flags = events[next++].flags;
        }
        if (s.gear != gear || s.events != flags) {
            std::fprintf(stderr, "Event mismatch at tick %u\n", static_cast<unsigned>(s.tick));
            CHECK(false);
        }
    }
    CHECK(next == std::size(events));
    struct Point { unsigned tick; double x, v, rpm; };
    constexpr Point samples[] = {
        {120, 1.924392907069, 3.847562210071, 720},
        {3600, 804.532597621833, 36.249771955358, 1384.639294235786},
        {7200, 1620.882038285257, 20.332459195182, 1553.285465341176},
        {8100, 1653.938170103698, 0, 720},
        {9300, 1544.621014700500, -20.560939908909, 2356.110159205135},
        {10000, 1510.830294250755, 0, 720}
    };
    for (const auto& p : samples) {
        const auto& s = rows.at(p.tick - 1);
        CHECK(std::abs(s.position_m - p.x) <= 1e-6);
        CHECK(std::abs(s.speed_m_s - p.v) <= 1e-7);
        CHECK(std::abs(s.rpm - p.rpm) <= 1e-5);
    }
}

void playback(const DriveReplay& plan) {
    std::vector<DriveState> baseline;
    for (int pass = 0; pass < 6; ++pass) {
        auto run = DriveSession::create(plan, synthetic_vehicle()).value();
        FrameClock clock(plan.time);
        std::uint64_t time = 0, frames = 0;
        while (!run.done()) {
            std::uint64_t count = 1;
            if (pass >= 2) {
                constexpr unsigned fps[]{30, 60, 120};
                constexpr unsigned delays[]{500000, 13333333, 158000000, 0, 31415926};
                const auto end = pass == 5 ? time + delays[frames % 5]
                                           : (frames + 1) * 1000000000 / fps[pass - 2];
                count = clock.advance(end - time, 8).value();
                time = end;
                ++frames;
                CHECK(frames <= 20000);
            }
            for (std::uint64_t step = 0; step < count && !run.done(); ++step) {
                const auto before = run.state();
                CHECK(run.advance());
                const auto& s = run.state();
                CHECK(equal(before, run.previous()) && s.tick == before.tick + 1);
                CHECK(std::isfinite(s.position_m) && std::isfinite(s.speed_m_s) && std::isfinite(s.rpm));
                if (!pass) baseline.push_back(s);
                else CHECK(equal(baseline.at(static_cast<std::size_t>(s.tick - 1)), s));
            }
        }
        const auto end = run.state();
        CHECK(end.tick == 10000 && !run.advance() && equal(run.state(), end));
        if (!pass) reference(baseline);
    }
}

} // namespace

int main() {
    parser_tests();
    clock_tests();
    std::ifstream file("examples/flat.drive", std::ios::binary);
    CHECK(file.good());
    const std::string text(std::istreambuf_iterator<char>{file}, {});
    playback(std::get<DriveReplay>(parse_drive(text)));
}
