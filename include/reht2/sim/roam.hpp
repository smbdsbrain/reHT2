#pragma once
#include <reht2/model/roam.hpp>

namespace reht2::sim {
struct SupportPoint {
    double z;
    unsigned material,room;
};
// Portals are oriented line segments with an independent vertical interval.
unsigned transit(const model::RoadCell&,model::RoadPoint from,model::RoadPoint to) noexcept;
std::optional<SupportPoint> footing(const model::RoadWindow&,unsigned id,model::RoadPoint p) noexcept;
struct Strike { double speed=0,along=0,left=0; };
void dent(model::TripState&,Strike) noexcept;
bool contact(const model::RoadWindow&,const model::TripState&,model::TripState&,bool damage,Strike* hit=nullptr) noexcept;
class Cruise {
    std::size_t cursor_=0;
public:
    model::TripInput command(const model::Trail&,const model::TripState&,std::optional<std::size_t> stop={}) noexcept;
    void rejoin(std::uint32_t station_mm) noexcept { cursor_=station_mm/2000; }
    bool arrived(const model::Trail&,const model::TripState&) const noexcept;
    std::size_t progress() const noexcept { return cursor_; }
};
} // namespace reht2::sim
