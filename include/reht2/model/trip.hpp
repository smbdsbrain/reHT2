#pragma once

#include <reht2/model/drive.hpp>

#include <array>
#include <cstddef>
#include <optional>
#include <memory>
#include <vector>

namespace reht2::model {

struct RoadPoint { double x, y, z; };
using Pavement = std::array<RoadPoint,3>;
using Barrier = std::array<RoadPoint,2>;
// Explicit test-course limits at the two portals outside the supported pair.
inline constexpr Barrier west_gate{{{-380,3607.6,3},{-380,3632.4,3}}};
inline constexpr Barrier east_gate{{{-83.263,3568.037,2},{-76.737,3591.963,2}}};

struct Zone {
    std::vector<Pavement> floor;
    std::vector<Barrier> walls;
    std::size_t bytes() const noexcept {
        return floor.capacity()*sizeof(Pavement) + walls.capacity()*sizeof(Barrier);
    }
};

struct RoadWindow;

// A bounded two-room working set. Both sides use the same world coordinates.
struct Passage {
    double seam = -200;
    std::array<std::optional<Zone>,2> zones;
    std::shared_ptr<const RoadWindow> world{};
    unsigned side(double x) const noexcept { return x < seam ? 0u : 1u; }
    std::size_t bytes() const noexcept {
        std::size_t n = sizeof(Passage);
        for (const auto& z : zones) if (z) n += z->bytes();
        return n;
    }
};

struct TripInput {
    DriverInput pedals;
    int steer = 0; // thousandths, positive to the left
    bool horn = false;
};

struct Spawn {
    double x = -284, y = 3613.5, ground = 3, yaw = 0, drop = 0;
    std::int32_t speed_mm_s = 0;
};

enum TripEvent : std::uint32_t {
    crossed = 8, impact = 16, airborne = 32, landed = 64, honked = 128
};

struct Suspension {
    double compression = 0;
    double height = 0;
    bool contact = false;
};

struct Rollover {
    // Rotation about the outside tyres, additional to suspension travel.
    double angle=0,rate=0,limit=0;
    bool tipped() const noexcept { return limit!=0.; }
    bool roof() const noexcept { return limit>3. || limit< -3.; }
};

struct TripState {
    DriveState drive;
    double x = 0, y = 0, z = 0, yaw = 0, pitch = 0, roll = 0;
    double vz = 0, pitch_rate = 0, roll_rate = 0;
    double steering = 0;
    std::array<Suspension,4> wheels{};
    unsigned contacts = 0, region = 0;
    int blocked_direction = 0;
    std::uint32_t events = 0;
    bool horn = false, braking = false;
    // FL, FC, FR, left, right, BL, BC, BR. Local damage remains on room changes.
    std::array<unsigned,8> dents{};
    unsigned surface=0;
    bool free_drive=false;
    Rollover tip{};
    double air_trim=0; // additional spring preload in metres of equivalent travel
};

inline constexpr double half_base = 1.55, half_track = .82, ride = .38;
inline constexpr double wheel_x(unsigned i) noexcept { return i < 2 ? half_base : -half_base; }
inline constexpr double wheel_y(unsigned i) noexcept { return i % 2 == 0 ? half_track : -half_track; }

} // namespace reht2::model
