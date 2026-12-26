#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/sim/circuit.hpp>
#include <reht2/sim/collision.hpp>
#include <reht2/sim/fuel.hpp>
#include <reht2/model/vehicle.hpp>

namespace reht2::session {

struct CircuitInput {
    DriveKey pedal=DriveKey::release;
    model::Turn turn=model::Turn::centre;
    bool withdraw=false;
};

struct CircuitCar {
    sim::RaceStanding standing;
    model::VehicleSpec vehicle{};
    model::TruckPose cab{};
    model::DriveState drive{};
    KeyPedals pedals{};
    double grade=0,offset=0;
    unsigned contacts=0,wet=0,works=0;
};

struct CircuitEntry {
    sim::Condition vehicle;
    std::uint64_t time=0;
    std::int64_t cash=0;
    unsigned streak=0;
};

struct CircuitEvent {
    std::uint32_t tick;
    unsigned slot;
    sim::Marker marker;
    unsigned value;
};

// RHTR contains a bounded input prefix. Replaying restores pedal history,
// every participant and the same marker order before accepting new input.
inline constexpr std::uint32_t race_limit=sim::green_tick+1800u*model::hz+1;
inline constexpr std::size_t circuit_save_limit=128+8*race_limit;
bool valid_circuit_file(base::ByteView);

class CircuitGame {
public:
    explicit CircuitGame(model::Circuit track);
    bool line_up(const std::vector<model::VehicleSpec>& vehicles,unsigned player_slot,
                 std::uint32_t seed,std::uint64_t fleet,std::uint64_t edition,
                 std::optional<CircuitEntry> entry={});
    bool step(std::optional<CircuitInput> player={});
    unsigned place(std::size_t index) const noexcept;
    const auto& cars() const noexcept { return cars_; }
    const auto& events() const noexcept { return events_; }
    const auto& entry() const noexcept { return entry_; }
    const auto& use() const noexcept { return use_; }
    const auto& prize() const noexcept { return prize_; }
    const auto& track() const noexcept { return track_; }
    auto tick() const noexcept { return tick_; }
    bool ended() const noexcept { return !cars_.empty() && !cars_[0].standing.lap.active(); }
    const auto& commands() const noexcept { return keys_; }
    std::vector<std::uint8_t> save() const;
    bool resume(base::ByteView);
private:
    struct Guide { model::Location p; double limit; };
    model::Circuit track_;
    model::CircuitGate common_;
    sim::TrackSurface surface_;
    sim::Fences fences_;
    std::vector<Guide> guide_;
    std::vector<CircuitCar> cars_;
    std::vector<CircuitEvent> events_;
    std::vector<std::pair<std::uint32_t,unsigned>> keys_;
    std::uint64_t fleet_=0,edition_=0;
    std::uint32_t tick_=0,seed_=0;
    double spacing_=0;
    sim::CircuitPrize prize_;
    std::optional<CircuitEntry> entry_;
    std::optional<sim::VehicleUse> use_;
    std::uint32_t starting_key() const;
    const Guide& at(int index) const noexcept;
    void project(CircuitCar&) const noexcept;
    CircuitInput autopilot(const CircuitCar&) const noexcept;
    void score(CircuitCar&,const sim::Motion&);
};

} // namespace reht2::session
