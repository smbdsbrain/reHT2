// Adapted from king_enhanced, Copyright (c) 2026 Alexey Voronov.
// SPDX-License-Identifier: MIT. See packaging/NOTICE.txt.
// src/io/GamepadRumble.cpp. Time and device writes are supplied by the caller.
#include <reht2/presentation/rumble.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
struct MotorMix { float mLow,mHigh; };
constexpr float kSlipThreshold=0.35f;
constexpr MotorMix kSlipMix{0.5f,0.15f};
constexpr MotorMix kRoughnessMix{0.15f,0.3f};
constexpr MotorMix kOffRoadMix{1.2f,2.0f};
constexpr MotorMix kImpactMix{1.0f,0.6f};
constexpr unsigned kHoldMs=250;
constexpr double kResendMs=100.0;
constexpr float kResendDelta=0.02f;
}

void GamepadRumble::impact(double now,float force,double seconds) noexcept {
    const float strength=std::min(std::fabs(force),1.0f);
    if (now>=end_ms_ || strength>impact_) impact_=strength;
    end_ms_=std::max(end_ms_,now+seconds*1000.0);
}

std::optional<Motors> GamepadRumble::update(double now,Vibration v,float gain) noexcept {
    float low=0,high=0;
    if (gain>0) {
        const float slip=std::max(std::fabs(v.slip)-kSlipThreshold,0.0f)/(1.0f-kSlipThreshold);
        low+=slip*kSlipMix.mLow+v.roughness*kRoughnessMix.mLow+v.off_road*kOffRoadMix.mLow;
        high+=slip*kSlipMix.mHigh+v.roughness*kRoughnessMix.mHigh+v.off_road*kOffRoadMix.mHigh;
        if (now<end_ms_) {
            low+=impact_*kImpactMix.mLow;
            high+=impact_*kImpactMix.mHigh;
        }
        low=std::clamp(low*gain,0.f,1.f);
        high=std::clamp(high*gain,0.f,1.f);
    } else end_ms_=now;
    const bool silent=low==0 && high==0;
    const bool changed=std::fabs(low-sent_low_)>kResendDelta || std::fabs(high-sent_high_)>kResendDelta ||
                       (silent && (sent_low_!=0 || sent_high_!=0));
    if (!changed && (silent || now-sent_ms_<=kResendMs)) return {};
    sent_low_=low;
    sent_high_=high;
    sent_ms_=now;
    return Motors{low,high,silent ? 0u : kHoldMs};
}
} // namespace reht2::presentation
