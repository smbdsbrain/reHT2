// Adapted from king_enhanced/src/input/TouchControls.cpp.
// Copyright (c) 2026 Alexey Voronov. MIT, see packaging/NOTICE.txt.
#include <reht2/session/touch.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
constexpr float unit=6.f, half=20.f*unit, minimum=.35f;
}
bool TouchControls::Rect::contains(float px,float py) const noexcept {
    return px>=x && px<x+w && py>=y && py<y+h;
}

void TouchControls::layout(unsigned width) noexcept {
    if (width==width_) return;
    reset();
    width_=width;
    const auto right=float(width);
    const auto u=std::min(unit,right/100.f);
    constexpr float bottom=600.f;
    const float margin=3*u, gap=3*u;
    rects_[gas]={right-margin-17*u,bottom-margin-40*u,17*u,40*u};
    rects_[brake]={rects_[gas].x-gap-17*u,bottom-margin-30*u,17*u,30*u};
    rects_[action]={rects_[gas].x+u,rects_[gas].y-gap-15*u,15*u,15*u};
    rects_[steer]={0,.22f*bottom,.45f*right,.78f*bottom};
}
void TouchControls::reset() noexcept {
    owners_={};
    values_={};
}
TouchControls::Rect TouchControls::button(Control c) const noexcept {
    if (c!=steer) return rects_[c];
    const auto w=std::min(2.f*half+60.f,float(width_)*.45f);
    const auto x=held(c) ? origin_x_ : .6f*w;
    // Keep the speed and gear display (the bottom 92 units) readable.
    const auto y=held(c) ? origin_y_ : 456.f;
    return {std::clamp(x-w*.5f,0.f,float(width_)-w),std::clamp(y-30.f,0.f,444.f),w,60};
}
TouchControls::Control TouchControls::find(std::int64_t id) const noexcept {
    for (unsigned i=0;i<count;++i) if (owners_[i]==id) return Control(i);
    return count;
}
bool TouchControls::press(std::int64_t id,float x,float y) noexcept {
    if (find(id)!=count) return false;
    for (auto c:{gas,brake,action,steer}) {
        if (held(c) || !rects_[c].contains(x*float(width_),y*600.f)) continue;
        owners_[c]=id;
        if (c==steer) {
            origin_x_=x*float(width_);
            origin_y_=y*600.f;
        }
        move(id,x,y);
        return c==action;
    }
    return false;
}
void TouchControls::move(std::int64_t id,float x,float y) noexcept {
    if (!std::isfinite(x) || !std::isfinite(y)) return;
    x*=float(width_);
    y*=600.f;
    auto c=find(id);
    if (c==steer) values_[steer]=std::clamp((x-origin_x_)/half,-1.f,1.f);
    if (c!=gas && c!=brake) return;
    const auto other=c==gas ? brake : gas;
    if (!held(other) && rects_[other].contains(x,y)) {
        release(id);
        c=other;
        owners_[c]=id;
    }
    const auto& pedal=rects_[c];
    const float travel=(pedal.y+pedal.h-y)/pedal.h;
    values_[c]=std::clamp(minimum+(1.f-minimum)*travel,minimum,1.f);
}
void TouchControls::release(std::int64_t id) noexcept {
    const auto c=find(id);
    if (c==count) return;
    owners_[c].reset();
    values_[c]=0;
}
model::TripInput TouchControls::apply(model::TripInput input,double speed) const noexcept {
    if (held(steer)) input.steer=-int(std::lround(900.f*values_[steer]));
    if (held(gas) || held(brake)) {
        Pad pad;
        pad.gas=int(std::lround(32767.f*values_[gas]));
        pad.brake=int(std::lround(32767.f*values_[brake]));
        auto pedal=Mapping{}.read(pad,speed).pedals;
        if (input.pedals.brake>pedal.brake) {
            pedal.throttle=0;
            pedal.brake=input.pedals.brake;
        }
        input.pedals=pedal;
    }
    return input;
}
} // namespace reht2::session
