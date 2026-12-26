#pragma once

#include <reht2/model/delivery.hpp>
#include <cstdint>

namespace reht2::sim {

// A police vehicle has a duty even while there is no order to stop the player.
// The player's warnings, in contrast, are shared across all nearby patrols.
struct PatrolStart {
    std::uint32_t link=0,goal=0;
    double along=0.,speed=0.;
    unsigned post_kmh=0; // enforcement threshold including the allowance
    double condition=1.;
    bool accepts=false;
};

struct PatrolResponse {
    bool priority=false, brake=false, stopped=false, disabled=false;
    static PatrolResponse decide(unsigned warning,double condition,double distance,
                                 double forward,double speed,double player_speed) noexcept;
};

struct Patrol {
    unsigned post_kmh=0;
    double condition=1.;
    PatrolResponse response{};
    bool approaching=false;
    bool accepts=false,checked=false;
    static double pace(double filtered_speed) noexcept;
    bool detects(double distance,double speed) const noexcept;
};

struct PatrolLog {
    static constexpr unsigned no_entry=34;
    bool restricted() const noexcept { return warning==no_entry; }
    std::uint32_t deployed=0,retired=0,approaches=0,renewed=0,alerts=0,detected=0;
    std::uint32_t activations=0,releases=0,active_ticks=0,braking=0;
    std::uint32_t calls=0,repeats=0,ignored=0,complied=0,crossed_red=0,yielded=0;
    unsigned warning=0;
    std::uint32_t since=0;
    void report() noexcept;
    void update(std::uint32_t tick,bool heard,bool stopped,double player_speed) noexcept;
};
} // namespace reht2::sim
