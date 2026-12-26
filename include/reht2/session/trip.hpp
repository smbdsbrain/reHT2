#pragma once

#include <reht2/model/roam.hpp>
#include <reht2/model/vehicle.hpp>

namespace reht2::session {

enum class Step { advanced, waiting, invalid };

class Trip {
public:
    [[nodiscard]] static std::optional<Trip> create(model::VehicleSpec spec, model::Passage road,
                                                   model::Spawn start = {});
    [[nodiscard]] const model::TripState& state() const noexcept { return current_; }
    [[nodiscard]] const model::TripState& previous() const noexcept { return previous_; }
    [[nodiscard]] const model::VehicleSpec& vehicle() const noexcept { return spec_; }
    [[nodiscard]] std::size_t resident() const noexcept { return road_.world ? road_.world->bytes() : road_.bytes(); }
    bool replace(std::shared_ptr<const model::RoadWindow> next) noexcept;
    [[nodiscard]] std::optional<unsigned> missing() const noexcept;
    [[nodiscard]] bool install(unsigned id, model::Zone zone);
    [[nodiscard]] Step step(model::TripInput input) noexcept;
    [[nodiscard]] bool reset(model::Spawn start) noexcept;

private:
    friend class Delivery;
    friend class RoadFleet;
    friend class RoadDesk;
    model::VehicleSpec spec_{};
    model::Passage road_;
    model::TripState previous_, current_;
    Trip() = default;
};

// Device snapshots are consumed only on tick boundaries. Stale controller
// samples are discarded on unplug. Unfocused samples never become held keys.
class TripControls {
public:
    void focus(bool active) noexcept;
    void keyboard(model::TripInput keys) noexcept;
    void controller(bool connected, model::TripInput pad = {}) noexcept;
    [[nodiscard]] model::TripInput sample() const noexcept;
private:
    bool active_ = true;
    model::TripInput keys_, pad_;
};

enum class Route { drive, shuttle, wall, drop };
[[nodiscard]] model::Spawn start_for(Route route);
[[nodiscard]] std::uint32_t duration(Route route) noexcept;
[[nodiscard]] model::TripInput command(Route route, std::uint64_t tick) noexcept;

} // namespace reht2::session
