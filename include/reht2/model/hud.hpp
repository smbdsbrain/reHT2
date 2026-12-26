#pragma once
#include <reht2/model/weather.hpp>

#include <reht2/model/drive.hpp>
#include <reht2/model/devices.hpp>
#include <reht2/model/vehicle.hpp>
#include <cstddef>
#include <optional>

namespace reht2::model {

// All clocks here are relative to the same player tick, even when a
// company predates this order or the other trucks keep driving afterwards.
struct PermitPanel {
    std::size_t count=0;
    std::uint64_t left_ticks=0;
};

struct OrderPanel {
    std::uint32_t left_ticks=0;
    unsigned place=0,field=0; // zero denotes an unavailable starting grid
    Capacity load{},capacity{};
    double integrity=1;
    std::int64_t maximum_micro=0,estimate_micro=0;
    std::optional<std::uint32_t> shown_id{};
    unsigned station=0;
};

struct ServicePanel {
    double fuel,litres,capacity,tyres,brakes,metres;
};

struct NavigatorPanel {
    std::int64_t remaining_mm;
    // Unit vector in the cab's reference frame. Zero at the target itself.
    double forward,left;
};

struct Nearby {
    enum class Action { load,workshop,pump,hire,buy,collect };
    Action action;
    std::uint32_t node=0,variant=0;
    std::int64_t price_micro=0;
    bool operator==(const Nearby& b) const noexcept {
        return action==b.action && node==b.node && variant==b.variant && price_micro==b.price_micro;
    }
};

struct Hud {
    std::uint32_t tick=0;
    DriveState drive{};
    std::int64_t cash_micro=0;
    std::optional<std::uint32_t> vehicle_price;
    std::optional<Nearby> nearby{};
    PermitPanel licences;
    std::optional<OrderPanel> order;
    std::optional<ServicePanel> service;
    bool radar=false;
    std::int64_t pending_fine_micro=0,last_fine_micro=0;
    unsigned fine_message=0,fine_reasons=0,payments=0;
    std::optional<DevicePanel> devices{};
    std::optional<NavigatorPanel> navigator{};
    std::optional<unsigned> hitch{};
    bool parking_brake=false;
    std::optional<WeatherFrame> weather{};
    std::int64_t demand_micro=0;
    unsigned escort_until=0,truce_until=0,held_until=0,held_driver=0;
    bool pursued=false;
};

} // namespace reht2::model
