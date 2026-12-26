// Adapted from king_enhanced, Copyright (c) 2026 Alexey Voronov.
// SPDX-License-Identifier: MIT. See packaging/NOTICE.txt.
// src/input/GamepadLayout.cpp. No platform key codes or global input state.
#include <reht2/session/player.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
constexpr float kStickDeadZone=0.08f;
constexpr float kStickOuterDeadZone=0.03f;
constexpr float kStickResponseExponent=1.0f;
constexpr float kTriggerDeadZone=0.03f;
constexpr float kTriggerOuterDeadZone=0.03f;

float Stretch(float magnitude,float inner,float outer) {
    if (magnitude<=inner) return 0.0f;
    return std::min((magnitude-inner)/(1.0f-inner-outer),1.0f);
}
float ApplyStickResponse(float value) {
    const float shaped=std::pow(Stretch(std::fabs(value),kStickDeadZone,kStickOuterDeadZone),kStickResponseExponent);
    return value<0.0f ? -shaped : shaped;
}
float ApplyTriggerResponse(float value) {
    return Stretch(std::max(value,0.0f),kTriggerDeadZone,kTriggerOuterDeadZone);
}
}

model::TripInput Mapping::gamepad(Pad p,double speed) const noexcept {
    // Preserve explicit steering calibration and the existing shared
    // reverse/brake interlock. Apply each dead zone exactly once.
    auto tuned=*this;
    const auto stick=[](int value) {
        const float span=value<0 ? 32768.f : 32767.f;
        return int(std::lround(span*ApplyStickResponse(float(value)/span)));
    };
    if (wheel.dead==Axis{}.dead) {
        tuned.wheel.dead=0;
        p.steering=stick(p.steering);
    }
    p.gas=int(std::lround(32767.f*ApplyTriggerResponse(float(p.gas)/32767.f)));
    p.brake=int(std::lround(32767.f*ApplyTriggerResponse(float(p.brake)/32767.f)));
    if (single) {
        tuned.combined.dead=0;
        p.combined=stick(p.combined);
    }
    return tuned.read(p,speed);
}
} // namespace reht2::session
