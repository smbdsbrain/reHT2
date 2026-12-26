#pragma once

#include <reht2/model/delivery.hpp>

namespace reht2::sim {

struct SpeedTicket {
    std::uint32_t tick, id, progress_mm, speed_milli_kmh, limit_kmh;
    std::int64_t cost_micro;
};

// Charges a driver only while facing into the active half of a radar.
// The two directions on the same road have independent device numbers.
class SpeedChecks {
public:
    bool prepare(std::vector<model::SpeedCamera> cameras,std::uint32_t length);
    void observe(std::uint32_t tick,const model::TruckPose& cab,std::uint32_t progress_mm,double speed,bool stealth=false);
    bool warning(std::uint32_t tick) const noexcept { return tick<warning_until_; }
    const auto& tickets() const noexcept { return tickets_; }
    const auto& cameras() const noexcept { return cameras_; }
    std::int64_t spent() const noexcept { return charged_; }

private:
    std::vector<model::SpeedCamera> cameras_;
    std::vector<SpeedTicket> tickets_;
    std::vector<std::uint32_t> last_;
    std::uint32_t warning_until_=0;
    std::int64_t charged_=0;
};

} // namespace reht2::sim
