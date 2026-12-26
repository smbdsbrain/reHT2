#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::sim {

// Observations outside the band agree on the mode. No attempt is made to
// infer transitions from the next saved position of a particular driver.
struct RivalMotion {
    enum class Mode { distant, driving, aligning };
    Mode mode=Mode::distant;
    std::uint32_t entries=0, exits=0, ticks=0, last_change=0;

    // Wheel travel, before the navigator rounds or joins road stations.
    // The local counter is cumulative across separate physical visits.
    std::uint64_t total_um=0,local_um=0;
    void advance(double travel) noexcept;

    static constexpr double enter_m=80., leave_m=250.;
    static constexpr unsigned spacing_mm=5000;
    static std::vector<double> limits(const model::Itinerary&);
    bool local() const noexcept { return mode==Mode::driving; }
    void observe(double metres,std::uint32_t tick) noexcept;
    // The target is a point in the lane ahead, not a new vehicle pose.
    static bool drive(model::TruckPose&,const model::TruckPose& target,double travel) noexcept;
    // Follow the moving lane, removing the remaining tracking error
    // over distance. No lateral relocation while standing still.
    model::TruckPose align(const model::TruckPose& cab,const model::TruckPose& before,
                           const model::TruckPose& after,double travel) noexcept;
};

} // namespace reht2::sim
