// Adapted from king_enhanced, Copyright (c) 2026 Alexey Voronov.
// SPDX-License-Identifier: MIT. See packaging/NOTICE.txt.
// BeamShape, HeadlightSettings and ColorSpace. Project-specific ES2 table below.
#include <reht2/presentation/headlights.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
constexpr float kDegToRad=3.14159265358979323846f/180.f;
constexpr float kRadToDeg=1.f/kDegToRad;
struct BeamSettings {
    float brightness,range,width,height,tilt,start;
    std::array<float,3> color;
};
struct LowBeamSettings : BeamSettings {
    bool cutTop,rightStep;
    float cutHeight;
};
inline constexpr float kBeamAimShare = 0.375f;
inline constexpr float kBeamAimHeight = 0.9f;
inline constexpr float kBeamDefaultStart = 0.5f;
inline constexpr float kBeamStartFadeScale = 0.5f;
inline constexpr float kBeamAttenuation0 = 1.0f;
inline constexpr float kBeamAttenuation2 = 1.0f;
struct BeamShape {
    float mIntensity {};
    float mColor[3] {};
    float mRange {};
    float mStart {};
    float mStartFade {};
    float mTilt {};
    float mInnerWidth {};
    float mOuterWidth {};
    float mCutoff {};
    float mCutoffSoftness {};
    float mRightRaise {};
    float mRightRaiseWidth {};
    float mBottomInner {};
    float mBottomOuter {};
    float mHotPosition {};
    float mHotWidth {};
    float mOutsideHot {};
    static BeamShape From(const BeamSettings& beam);
    static BeamShape From(const LowBeamSettings& beam);
    float Profile(float h, float v) const;
    float Top(float h) const;
    float Falloff(float dist) const;
    float Onset(float along) const;
};
LowBeamSettings DefaultLowBeam() {
    LowBeamSettings low;
    low.brightness = 482.0f;
    low.color      = {1.0f, 0.93f, 0.82f};
    low.range      = 12.0f;
    low.width      = 61.2f;
    low.height     = 60.0f;
    low.tilt       = 5.69f;
    low.start      = kBeamDefaultStart;
    low.cutTop     = true;
    low.cutHeight  = -0.6f;
    low.rightStep  = true;
    return low;
}

BeamSettings DefaultHighBeam() {
    BeamSettings high = DefaultLowBeam();
    high.brightness   = 2073.0f;
    high.range        = 60.0f;
    high.width        = 59.9f;
    high.height       = 40.3f;
    high.tilt         = 10.0f;
    return high;
}



inline float LinearToSrgb(float value) {
    return value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

namespace {


constexpr float kInnerWidthShare  = 1.0f / 3.0f;
constexpr float kInnerBottomShare = 0.6f;
constexpr float kUncutTopShare      = 0.5f;
constexpr float kUncutSoftnessShare = 1.0f / 3.0f;
constexpr float kCutSoftness    = 1.15f;
constexpr float kRightStepRaise = 1.5f;
constexpr float kRightStepWidth = 7.4f;
constexpr float kHotWidth    = 1.5f;
constexpr float kHotStrength = 20.0f;

float TanDeg(float degrees) {
    return std::tan(degrees * kDegToRad);
}

float SmoothStep(float edge0, float edge1, float x) {
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

BeamShape MakeShape(const BeamSettings& beam, float cutoff, float softness, float raise) {
    BeamShape s;
    s.mIntensity = beam.brightness;
    for (unsigned i = 0; i < 3; ++i) {
        s.mColor[i] = beam.color[i];
    }
    s.mRange           = beam.range;
    s.mStart           = beam.start;
    s.mStartFade       = std::sqrt(s.mStart * kBeamStartFadeScale);
    s.mTilt            = beam.tilt * kDegToRad;
    s.mOuterWidth      = TanDeg(beam.width);
    s.mInnerWidth      = TanDeg(beam.width * kInnerWidthShare);
    s.mBottomOuter     = TanDeg(beam.height);
    s.mBottomInner     = TanDeg(beam.height * kInnerBottomShare);
    s.mCutoff          = TanDeg(cutoff);
    s.mCutoffSoftness  = TanDeg(softness);
    s.mRightRaise      = TanDeg(raise);
    s.mRightRaiseWidth = TanDeg(kRightStepWidth);
    const float aim = -std::atan(kBeamAimHeight / (kBeamAimShare * beam.range)) * kRadToDeg;
    s.mHotPosition  = TanDeg(std::min(aim, cutoff - softness));
    s.mHotWidth     = TanDeg(kHotWidth);
    s.mOutsideHot   = 1.0f / kHotStrength;
    return s;
}

}

BeamShape BeamShape::From(const BeamSettings& beam) {
    return MakeShape(beam, beam.height * kUncutTopShare, beam.height * kUncutSoftnessShare, 0.0f);
}

BeamShape BeamShape::From(const LowBeamSettings& beam) {
    if (!beam.cutTop) {
        return From(static_cast<const BeamSettings&>(beam));
    }
    BeamShape s = MakeShape(beam, beam.cutHeight, kCutSoftness, beam.rightStep ? kRightStepRaise : 0.0f);
    return s;
}

float BeamShape::Top(float h) const {
    return mCutoff + mRightRaise * std::clamp(h / mRightRaiseWidth, 0.0f, 1.0f);
}

float BeamShape::Profile(float h, float v) const {
    const float side   = 1.0f - SmoothStep(mInnerWidth, mOuterWidth, std::fabs(h));
    const float cutoff = Top(h);
    const float top    = 1.0f - SmoothStep(cutoff - mCutoffSoftness, cutoff + mCutoffSoftness, v);
    const float bottom = 1.0f - SmoothStep(mBottomInner, mBottomOuter, -v);
    const float hot    = mHotWidth / std::max(std::fabs(v - mHotPosition), mHotWidth);
    return side * top * bottom * (mOutsideHot + (1.0f - mOutsideHot) * hot * hot);
}

float BeamShape::Onset(float along) const {
    if (along <= mStart) {
        return 0.0f;
    }
    return mStartFade > 0.0f ? SmoothStep(mStart, mStart + mStartFade, along) : 1.0f;
}

float BeamShape::Falloff(float dist) const {
    if (dist >= mRange) {
        return 0.0f;
    }
    const float ratio  = dist / mRange;
    const float window = std::clamp(1.0f - ratio * ratio * ratio * ratio, 0.0f, 1.0f);
    return window * window / (kBeamAttenuation0 + kBeamAttenuation2 * dist * dist);
}
} // namespace

const Headlights& headlights() {
    // Precompute both profiles once. Linear sampling on ES2 needs no floating
    // point texture extension. R/G are angular profiles and B/A store the
    // square roots of radial gains so distant highlights survive quantization.
    static const auto table=[] {
        Headlights lights;
        constexpr unsigned n=Headlights::side;
        const auto low=BeamShape::From(DefaultLowBeam()),high=BeamShape::From(DefaultHighBeam());
        for (unsigned i=0;i<3;++i) lights.tint[i]=LinearToSrgb(low.mColor[i]);
        lights.tilt={std::tan(low.mTilt),std::tan(high.mTilt)};
        for (unsigned y=0;y<n;++y) for (unsigned x=0;x<n;++x) {
            const float u=(float(x)+.5f)/n,v=(float(y)+.5f)/n;
            const auto encode=[](float f){return static_cast<std::uint8_t>(std::lround(255*std::clamp(f,0.f,1.f)));};
            const auto offset=4*(n*y+x);
            for (unsigned i=0;i<2;++i) {
                const auto& beam=i ? high : low;
                lights.pixels[offset+i]=encode(beam.Profile(4*u-2,2*v-1.6f));
                const auto d=u*beam.mRange;
                const auto energy=beam.Onset(d)*beam.Falloff(d)*beam.mIntensity;
                lights.pixels[offset+2+i]=encode(std::sqrt(energy/64.f));
            }
        }
        lights.range={low.mRange,high.mRange};
        return lights;
    }();
    return table;
}
} // namespace reht2::presentation
