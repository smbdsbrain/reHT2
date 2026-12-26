#pragma once

#include <reht2/model/map.hpp>
#include <map>

namespace reht2::presentation {
enum class MapView { hidden,world,local };
struct Projected {
    double x,y,z;
    bool visible;
};
struct MapFrame {
    unsigned width=0,height=0;
    double zoom=0.,cx=0.,cy=0.;
    Projected project(const model::Location&) const noexcept;
    unsigned heading(double yaw) const noexcept;
};
struct FleetPin {
    std::uint32_t driver,vehicle,color;
    model::Location at;
};
class TravelMap {
public:
    void tab() noexcept;
    MapView view() const noexcept { return view_; }
    MapFrame frame(const model::RoadAtlas&,const model::TruckPose&,unsigned width,unsigned height) const;
    // One bit per kind. Keep coincident anchors separate, including different floors.
    void filter(unsigned bits) noexcept { filter_=bits; }
    bool shown(model::Place type) const noexcept;
    void destination(std::optional<model::Landmark> p) { target_=std::move(p); }
    const auto& target() const noexcept { return target_; }
    bool pulse(std::uint64_t tick) const noexcept;
    bool locate(FleetPin vehicle);
    bool focus(std::uint32_t driver);
    void dismiss(std::uint32_t driver);
    std::uint32_t focus() const noexcept { return driver_; }
    const auto& fleet() const noexcept { return fleet_; }
private:
    MapView view_=MapView::hidden;
    unsigned filter_=255;
    std::optional<model::Landmark> target_;
    std::map<std::uint32_t,FleetPin> fleet_;
    std::uint32_t driver_=0;
};
} // namespace reht2::presentation
