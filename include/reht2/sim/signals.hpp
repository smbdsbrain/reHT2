#pragma once

#include <reht2/model/traffic_network.hpp>

namespace reht2::sim {

struct SignalClock {
    static constexpr unsigned period=30*model::hz;
    unsigned phase=0,cycle_tick=0;
    std::array<unsigned,2> frames{};
    // The logical right of way does not follow the colour alone during
    // either yellow interval. The event after the line always permits exit.
    bool allows(unsigned code) const noexcept;
    bool stop(unsigned code,double gap,double speed) const noexcept;
};

SignalClock signal_clock(std::uint64_t tick,unsigned offset=0) noexcept;
const model::SignalArm* approach(const model::TrafficSignals&,const std::string& room,
                                 const model::TruckPose&) noexcept;
const model::SignalArm* approach(const model::TrafficSignals&,const model::Itinerary&,
                                 double metres,const model::TruckPose&) noexcept;

enum class SignalUser { player, rival, traffic };
struct SignalCounts {
    std::uint32_t stops=0,waiting_ticks=0,restarts=0,crossed=0,forbidden=0;
    void observe(const model::SignalArm*,const SignalClock&,const model::TruckPose& before,
                 const model::TruckPose& after,double speed,bool& waiting) noexcept;
};

} // namespace reht2::sim
