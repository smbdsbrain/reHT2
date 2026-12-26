#include <reht2/presentation/map.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::presentation {
void TravelMap::tab() noexcept {
    view_=view_==MapView::hidden ? MapView::world : view_==MapView::world ? MapView::local : MapView::hidden;
}

MapFrame TravelMap::frame(const model::RoadAtlas& atlas,const model::TruckPose& player,unsigned w,unsigned h) const {
    const auto dx=atlas.high[0]-atlas.low[0],dy=atlas.high[1]-atlas.low[1];
    if (view_==MapView::hidden || !w || !h || !(dx>0. && dy>0.)) return {};
    const auto scale=std::min(w/dx,h/dy);
    if (view_==MapView::local) {
        const auto it=fleet_.find(driver_);
        if (it!=fleet_.end()) return {w,h,2.*scale,it->second.at[0],it->second.at[1]};
        return {w,h,2.*scale,player.x,player.y};
    }
    return {w,h,scale,atlas.low[0]+dx*.5,atlas.low[1]+dy*.5};
}

Projected MapFrame::project(const model::Location& p) const noexcept {
    const auto x=width*.5+zoom*(p[0]-cx),y=height*.5-zoom*(p[1]-cy);
    return {x,y,p[2],zoom>0. && x>=0. && y>=0. && x<=width && y<=height};
}

unsigned MapFrame::heading(double yaw) const noexcept {
    if (!std::isfinite(yaw)) return 0;
    constexpr double turn=6.283185307179586;
    return static_cast<unsigned>(16+std::lround(-16.*std::remainder(yaw,turn)/turn))%16;
}

bool TravelMap::shown(model::Place type) const noexcept {
    const auto bit=static_cast<unsigned>(type);
    return view_!=MapView::hidden && bit<8 && (filter_&(1u<<bit));
}

bool TravelMap::pulse(std::uint64_t tick) const noexcept {
    return target_ && view_!=MapView::hidden && tick%model::hz<model::hz/2;
}

bool TravelMap::locate(FleetPin pin) {
    if (!pin.driver || (fleet_.size()>=256 && !fleet_.count(pin.driver))) return false;
    for (double v:pin.at) if (!(std::abs(v)<1e7)) return false;
    fleet_[pin.driver]=pin;
    return true;
}
bool TravelMap::focus(std::uint32_t id) {
    if (id && !fleet_.count(id)) return false;
    driver_=id;
    return true;
}
void TravelMap::dismiss(std::uint32_t id) {
    fleet_.erase(id);
    if (driver_==id) driver_=0;
}
} // namespace reht2::presentation
