#include <reht2/sim/delivery.hpp>
#include <reht2/sim/drive.hpp>
#include <reht2/sim/steering.hpp>
#include <reht2/sim/wheels.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;

Location locate(const Itinerary& route, std::uint32_t mm) {
    const auto& marks = route.marks;
    auto b = std::upper_bound(marks.begin(),marks.end(),mm,
        [](auto d,const RoadMark& p) { return d < p.mm; });
    if (b==marks.begin()) return {};
    if (b==marks.end()) return marks.back().xyz;
    const auto& a = *(b-1);
    const double t = static_cast<double>(mm-a.mm)/(b->mm-a.mm);
    Location result{};
    for (unsigned i=0;i<3;++i) result[i] = a.xyz[i] + t*(b->xyz[i]-a.xyz[i]);
    return result;
}

std::uint32_t car_position(const TrafficCar& car, std::uint64_t tick) noexcept {
    const auto mm = car.start_mm + tick*car.mm_s/hz;
    return mm >= car.exit_mm ? car.exit_mm : static_cast<std::uint32_t>(mm);
}

bool at_dock(const Itinerary& route, const DriveState& d) noexcept {
    const auto left = route.length()*.001 - d.position_m;
    if (d.speed_m_s!=0 || left<0 || left>1 || route.marks.empty()) return false;
    const auto p = locate(route,static_cast<std::uint32_t>(d.position_m*1000+.5));
    const auto& goal = route.marks.back().xyz;
    double sum = 0;
    for (unsigned i=0;i<3;++i) sum += (p[i]-goal[i])*(p[i]-goal[i]);
    return sum <= 1.;
}

bool advance_van(const VehicleSpec& van, const Itinerary& route, const std::array<TrafficCar,3>& cars,
                 DeliveryState& s, std::optional<DriverInput> input, Turn turn, bool scripted_traffic,
                 std::optional<RoadLoad> load) noexcept {
    auto& d = s.drive;
    const auto before=d.position_m;
    const auto station=route.receiver ? s.road.mm*.001 : before;
    const auto left = route.length()*.001 - station;
    double target = 18.;
    if (scripted_traffic) for (const auto& car : cars) {
        const auto pos = car_position(car,d.tick);
        if (pos == car.exit_mm) continue;
        const double gap = pos*.001-station;
        if (gap<4) return false;
        if (gap < 45 && car.mm_s*.001 < target) {
            target = car.mm_s*.001;
            ++s.following_ticks;
            break;
        }
    }
    const auto decel = std::min(8.,static_cast<double>(van.brake_power_raw)/van.mass_kg)+.15;
    const auto v = d.speed_m_s;
    const bool brake = s.tick<s.hold_until || v>target+.08 || left <= .45+v*v/(2*decel);
    const unsigned throttle = !brake && v<target ? 1000u : 0u;
    const DriverInput automatic{Selector::drive,throttle,brake ? 1000u : 0u};
    const auto controls=input.value_or(automatic);
    if (load) {
        if (!step_loaded(van,{},controls,*load,d)) return false;
    } else if (!step_drive(van,{},controls,d)) return false;
    // Keep progress and speed on an explicit micrometre grid at tick boundaries.
    d.position_m = std::round(d.position_m*1e6)*1e-6;
    d.speed_m_s = std::round(d.speed_m_s*1e6)*1e-6;
    if (route.receiver) {
        const auto ds=(d.position_m-before)/std::sqrt(1+s.road.grade*s.road.grade);
        const auto side=load && load->running ? load->running->frame().lateral : 1000.;
        if (!steer(s.cab,turn,ds,side) || !project(route,s.cab,s.road)) return false;
        s.cab.z=s.road.height;
        return true;
    }
    return d.position_m >= 0 && d.position_m <= route.length()*.001;
}
} // namespace reht2::sim
