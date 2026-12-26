#include <reht2/sim/radar.hpp>

#include <cmath>
#include <limits>
#include <utility>

namespace reht2::sim {

bool SpeedChecks::prepare(std::vector<model::SpeedCamera> cameras,std::uint32_t length) {
    if (cameras.size()>256 || !length || !cameras_.empty() || !tickets_.empty()) return false;
    for (const auto& c:cameras) {
        if (c.id==std::numeric_limits<std::uint32_t>::max() || c.begin_mm>=c.end_mm || c.end_mm>length ||
            !(std::abs(std::hypot(c.nx,c.ny)-1.)<1e-5 && std::abs(c.offset)<=1e7 &&
              c.threshold_kmh>5 && c.threshold_kmh<=360 && std::floor(c.threshold_kmh)==c.threshold_kmh &&
              c.warning_m>0 && c.warning_m<=200 && c.active_m>0 && c.active_m<=200)) return false;
    }
    cameras_=std::move(cameras);
    last_.resize(cameras_.size());
    return true;
}

void SpeedChecks::observe(std::uint32_t tick,const model::TruckPose& cab,std::uint32_t progress,double speed,bool stealth) {
    if (!tick || tick>model::hz*model::max_seconds || !(speed>=0 && speed<=1000)) return;
    for (std::size_t i=0;i<cameras_.size();++i) {
        const auto& c=cameras_[i];
        if (progress<c.begin_mm || progress>c.end_mm) continue;
        const double s=c.nx*cab.x+c.ny*cab.y+c.offset;
        if (!(s>=-c.warning_m && s<=c.active_m &&
              c.nx*std::cos(cab.yaw)+c.ny*std::sin(cab.yaw)>0)) continue;
        if (stealth && s>=0) continue;
        warning_until_=tick+model::hz/2;
        if (s<0 || speed*3.6<=c.threshold_kmh || (last_[i] && tick<=last_[i]+3*model::hz)) continue;
        const auto limit=c.threshold_kmh-5.;
        const auto level=speed>(limit+40.)/3.6 ? 3 : speed>(limit+20.)/3.6 ? 2 : 1;
        const auto amount=level*250000000ll;
        charged_+=amount;
        tickets_.push_back({tick,c.id,progress,static_cast<std::uint32_t>(std::llround(speed*3600.)),
                            static_cast<std::uint32_t>(limit),amount});
        // Some rooms share the same device, or the route visits one room twice.
        for (std::size_t j=0;j<cameras_.size();++j)
            if (cameras_[j].id==c.id) last_[j]=tick;
    }
}

} // namespace reht2::sim
