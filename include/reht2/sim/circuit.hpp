#pragma once

#include <reht2/model/circuit.hpp>
#include <reht2/sim/licences.hpp>
#include <map>

namespace reht2::sim {

// Time is the shared 120 Hz clock. Calendar input is the ordinary
// network cost to the last member of the assembled starting grid.
struct RaceInvitation {
    std::uint64_t announced=0,deadline=0;
    static std::optional<RaceInvitation> make(std::uint64_t now,double camera_m,
                                              double cost_m,unsigned ready,unsigned needed=4);
    bool enter(std::uint64_t now) const noexcept { return announced<=now && now<=deadline; }
    static bool ready_again(std::uint64_t end,std::uint64_t now) noexcept {
        return now>end && now-end>300u*model::hz;
    }
};

enum class StartLamp { dark,amber,green,off };
inline constexpr std::uint32_t green_tick=7*model::hz/2+1;
StartLamp start_lamp(std::uint32_t tick) noexcept;

// A lap needs all five directed player events. A computer vehicle
// follows the three waypoint nodes, then crosses its common finish.
struct LapState {
    std::array<std::uint32_t,3> splits{};
    unsigned laps=0,expected=0,targets=0,warnings=0;
    std::uint32_t finish=0;
    double fraction=0;
    bool withdrawn=false;
    bool active() const noexcept { return !withdrawn && finish==0; }
};
enum class Marker { ignored,missed,checkpoint,lap,finish };
Marker player_marker(LapState&,unsigned value,std::uint32_t elapsed,double fraction=1.) noexcept;
Marker rival_target(const model::Circuit&,LapState&,const model::Location&) noexcept;
Marker rival_line(LapState&,std::uint32_t elapsed,double fraction=1.) noexcept;
std::optional<double> gate_crossing(const model::CircuitGate&,const model::Location& a,
                                    const model::Location& b) noexcept;
enum class CircuitAccess { none,enter,withdraw,late,waiting };
CircuitAccess crossing_access(const model::Circuit&,const model::Location& a,const model::Location& b,
                              bool racing,std::optional<RaceInvitation>,std::uint64_t now) noexcept;

struct RaceStanding {
    LapState lap{};
    double station=0;
    unsigned slot=0;
    bool computer=false;
};
bool circuit_ahead(const model::Circuit&,const RaceStanding&,const RaceStanding&) noexcept;

struct CircuitPrize {
    bool settled=false;
    std::int64_t amount_micro=0;
    Licences licences;
    unsigned streak=0;
    bool award(const LapState&,unsigned place,unsigned entrants,std::uint64_t now,std::uint32_t seed,unsigned previous=0);
};

// XY position on an individual triangle, with a deck-height guard.
struct TrackSample { unsigned material=0; double z=0; };
class TrackSurface {
public:
    bool build(const model::Circuit&);
    TrackSample query(const model::Circuit&,const model::Location&) const noexcept;
private:
    std::map<std::pair<int,int>,std::vector<std::size_t>> cells_;
};

} // namespace reht2::sim
