#pragma once

#include <reht2/model/drive.hpp>
#include <reht2/model/freight.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace reht2::model {

using Location = std::array<double,3>;
struct Fence { Location a{}, b{}; };
struct SpeedCamera {
    std::uint32_t id=0, begin_mm=0, end_mm=0;
    double threshold_kmh=0;
    // Signed distance to the measuring plane is nx*x + ny*y + offset.
    double nx=0, ny=0, offset=0, warning_m=0, active_m=0;
};
struct RoadMark {
    Location xyz;
    std::uint32_t mm;
    double width_m = 0; // WAY width of the incoming span, zero if unspecified.
    std::uint32_t flags=0, road_class=0;
};
struct RoadLeg {
    std::string room;
    std::uint32_t end_mm;
    bool joint;
    // Catalogue order among open RSEG records. Unassigned for synthetic roads and seams.
    std::uint32_t link=~std::uint32_t{0};
    bool forward=true;
};
struct ReceivingArea {
    Location centre{};
    double c = 1, s = 0;
    double half_x = 0, half_y = 0, half_z = 2;
    std::uint32_t store = 0;
    std::uint64_t map_key = 0;
    std::string destination{}; // Explicit named dock, independent of numbered warehouse codes.
};

struct Itinerary {
    std::string from, to, closed;
    std::uint64_t dataset = 0, edition = 0;
    std::vector<RoadMark> marks;
    std::vector<RoadLeg> legs;
    double metres = 0; // Unrounded sum for contract pricing. Progress uses millimetres.
    std::optional<ReceivingArea> receiver{};
    std::optional<FreightDistances> pricing{};
    std::uint32_t length() const noexcept { return marks.empty() ? 0 : marks.back().mm; }
};

inline constexpr std::uint32_t hz = 120, max_seconds = 7200, initial_cents = 100000;
enum class Instruction : std::uint8_t { none, cancel, hold };
// waybill-v1 imports an observation. freight-v1 starts with a product
// and derives the shipment from the vehicle, initially intact and first.
struct Waybill {
    std::string cargo;
    std::uint32_t slot = 0, quantity_micro = 0, integrity_ppb = 0;
    std::uint64_t opening_micro = 0;
    std::uint32_t ahead = 0;
    // Optional distance recorded when accepting the order. The route itself
    // must still be planned and driven independently.
    std::uint32_t contract_mm = 0;
    std::optional<Product> product{};
};

enum class DepotAction { none, load, drop, hitch, reverse, parking };
struct Order {
    std::string from = "0800", to = "1101", closed;
    std::uint32_t seed = 42, kilograms = 500, seconds = 0;
    Instruction instruction = Instruction::none;
    std::uint32_t at = 0;
    std::optional<Waybill> bill;
};

enum class Phase : std::uint8_t { offered, accepted, driving, unloading, delivered, paid, failed };
struct TrafficCar {
    std::uint32_t start_mm, exit_mm, mm_s;
};
enum class Turn { centre, left, right };

// World coordinates at the cab. The route projection is an observation,
// never a constraint on the truck's horizontal position or heading.
struct TruckPose {
    double x = 0, y = 0, z = 0, yaw = 0;
    double wheel = 0, yaw_rate = 0;
};
struct RoadPosition {
    std::uint32_t mm = 0;
    double offset = 0, grade = 0, height = 0;
};
struct DeliveryState {
    Phase phase = Phase::offered;
    std::uint32_t tick = 0, since = 0, cargo = 0, received = 0;
    std::int64_t balance = initial_cents;
    std::uint32_t following_ticks = 0, hold_until = 0;
    DriveState drive{};
    TruckPose cab{};
    RoadPosition road{};
};
struct DeliveryEvent {
    std::uint32_t tick;
    std::string name;
};

} // namespace reht2::model
