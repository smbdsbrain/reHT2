#include <reht2/session/trip.hpp>
#include <reht2/sim/trip.hpp>

#include <cmath>
#include <utility>

namespace reht2::session {

std::optional<Trip> Trip::create(model::VehicleSpec spec, model::Passage road, model::Spawn start) {
    if (!std::isfinite(road.seam) || road.bytes() > 1024*1024) return std::nullopt;
    const auto state = sim::spawn(spec,road,start);
    if (!state) return std::nullopt;
    Trip trip;
    trip.road_ = std::move(road);
    trip.spec_ = std::move(spec);
    trip.current_ = trip.previous_ = *state;
    return trip;
}

bool Trip::replace(std::shared_ptr<const model::RoadWindow> next) noexcept {
    if (!road_.world || !next || next->cells.empty() || next->cells.front().id!=current_.region) return false;
    road_.world=std::move(next);
    return true;
}

std::optional<unsigned> Trip::missing() const noexcept {
    if (road_.world) return {};
    const unsigned other = 1 - current_.region;
    if (std::abs(current_.x-road_.seam) <= 5 && !road_.zones[other]) return other;
    return std::nullopt;
}

bool Trip::install(unsigned id, model::Zone zone) {
    if (missing() != id || zone.floor.empty() || zone.bytes()+resident() > 1024*1024) return false;
    road_.zones[id] = std::move(zone);
    for (double offset : {-model::half_track,0.,model::half_track}) {
        const auto y = current_.y + offset;
        const auto l = sim::height(road_,road_.seam-.001,y);
        const auto r = sim::height(road_,road_.seam+.001,y);
        if (!l || !r || std::abs(*l-*r) > .05) {
            road_.zones[id].reset();
            return false;
        }
    }
    return true;
}

bool Trip::reset(model::Spawn start) noexcept {
    const auto state = sim::spawn(spec_,road_,start);
    if (!state) return false;
    current_ = previous_ = *state;
    return true;
}

Step Trip::step(model::TripInput input) noexcept {
    if (missing()) return Step::waiting;
    auto next = current_;
    if (!sim::step_trip(spec_,road_,input,next)) return Step::invalid;
    previous_ = current_;
    current_ = next;
    return Step::advanced;
}

void TripControls::focus(bool active) noexcept {
    active_ = active;
    if (!active) keys_ = pad_ = {};
}
void TripControls::keyboard(model::TripInput keys) noexcept {
    if (active_) keys_ = keys;
}
void TripControls::controller(bool connected, model::TripInput pad) noexcept {
    pad_ = connected && active_ ? pad : model::TripInput{};
}
model::TripInput TripControls::sample() const noexcept {
    auto out = keys_;
    if (!out.steer) out.steer = pad_.steer;
    // An idle or disconnected pad must not shift a coasting vehicle into neutral.
    if (!out.pedals.throttle && !out.pedals.brake &&
        (pad_.pedals.throttle || pad_.pedals.brake)) out.pedals = pad_.pedals;
    out.horn = out.horn || pad_.horn;
    return out;
}

model::Spawn start_for(Route route) {
    model::Spawn start;
    if (route == Route::shuttle) start.x = -208;
    if (route == Route::drop) start.drop = 1;
    return start;
}

std::uint32_t duration(Route route) noexcept {
    switch (route) {
    case Route::shuttle: return 10*800;
    case Route::wall: return 600;
    case Route::drop: return 480;
    default: return 1760;
    }
}

model::TripInput command(Route route, std::uint64_t tick) noexcept {
    using model::Selector;
    model::TripInput result;
    result.pedals.selector = Selector::drive;
    if (route == Route::shuttle) {
        const auto phase = tick%800;
        if (phase >= 400) result.pedals.selector = Selector::reverse;
        if (phase%400 < (phase < 400 ? 190u : 201u)) result.pedals.throttle = phase < 400 ? 1000 : 962;
        else result.pedals.brake = 1000;
    } else if (route == Route::wall) {
        result.steer = tick < 160 ? -600 : 0;
        if (tick < 400) result.pedals.throttle = 1000;
        else result.pedals.brake = 1000;
    } else if (route == Route::drive) {
        if (tick < 550) result.pedals.throttle = 1000;
        if (tick >= 1370) result.pedals.brake = 1000;
        if (tick >= 780 && tick < 1180) result.steer = -48;
        result.horn = tick >= 300 && tick < 328;
    }
    return result;
}

} // namespace reht2::session
