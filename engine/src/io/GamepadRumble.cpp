#include "io/GamepadRumble.h"

#include "core/GameClock.h"
#include "input/InputPoll.h"
#include "platform/Joystick.h"
#ifdef __ANDROID__
#include "input/ControlsSettings.h"
#endif

#include <algorithm>
#include <cmath>

GamepadRumble gGamepadRumble;

namespace {

// Вклад каждого сигнала в моторы: low - тяжёлый низкочастотный, high - лёгкий
// высокочастотный. Сумма по мотору обрезается до 1.
struct MotorMix {
    float mLow;
    float mHigh;
};
// Увод ниже порога - обычное прохождение поворота, вибрирует только занос
constexpr float kSlipThreshold = 0.35f;
constexpr MotorMix kSlipMix {0.5f, 0.15f};
constexpr MotorMix kBumpMix {0.15f, 0.3f};
constexpr double kBumpMs = 80.0;
// Амплитуда offRoad 0..0.5 - вклад удваивается
constexpr MotorMix kOffRoadMix {1.2f, 2.0f};
constexpr MotorMix kImpactMix {1.0f, 0.6f};
constexpr float kMasterGain = 1.0f;

// Моторы держатся столько без нового значения: при остановке кадров вибрация
// гаснет сама
constexpr uint32 kHoldMs     = 250;
constexpr double kResendMs   = 100.0;
constexpr float kResendDelta = 0.02f;

} // namespace

bool GamepadRumble::IsAvailable() {
    return gJoyDeviceCaps && gJoyDeviceCaps->mKind == platform::JoyDeviceKind::Gamepad && gJoyDeviceCaps->mHasRumble;
}

void GamepadRumble::Impact(float force, float durationSec) {
    const float strength = std::min(std::fabs(force), 1.0f);
    const double now     = GameTimeMs();
    if (now >= mImpactEndMs || strength > mImpact) {
        mImpact = strength;
    }
    mImpactEndMs = std::max(mImpactEndMs, now + durationSec * 1000.0);
}

void GamepadRumble::SuspensionHit(int32 left, int32 right, float mass) {
    if ((!left && !right) || !(mass > 0.0f) || mPaused) return;
    // Нормируем импульс по массе машины. Одинаковое изменение скорости
    // даёт одинаковую отдачу у легковой и гружёной машины. Максимум при 1 м/с.
    const float deltaV = (std::fabs(static_cast<float>(left)) + std::fabs(static_cast<float>(right))) / mass;
    if (deltaV < 0.1f) return;
    const double now = GameTimeMs();
    const float level = std::min(deltaV, 1.0f);
    mBump = now < mBumpEndMs ? std::max(mBump, level) : level;
    mBumpEndMs = now + kBumpMs;
}

void GamepadRumble::SetPaused(bool paused) {
    if (paused == mPaused) {
        return;
    }
    mPaused = paused;
    if (paused) mBumpEndMs = 0;
    if (paused && IsAvailable()) {
        Send(0.0f, 0.0f);
    }
}

void GamepadRumble::Update(int32 active) {
    float low  = 0.0f;
    float high = 0.0f;
    if (active && !mPaused) {
        const float slip = std::max(std::fabs(mSlip) - kSlipThreshold, 0.0f) / (1.0f - kSlipThreshold);
        low += slip * kSlipMix.mLow + mOffRoad * kOffRoadMix.mLow;
        high += slip * kSlipMix.mHigh + mOffRoad * kOffRoadMix.mHigh;
        const double now = GameTimeMs();
        if (now < mBumpEndMs) {
            low += mBump * kBumpMix.mLow;
            high += mBump * kBumpMix.mHigh;
        }
        if (now < mImpactEndMs) {
            low += mImpact * kImpactMix.mLow;
            high += mImpact * kImpactMix.mHigh;
        }
        low  = std::min(low * kMasterGain, 1.0f);
        high = std::min(high * kMasterGain, 1.0f);
    } else {
        mBumpEndMs = 0;
    }
    mSlip    = 0.0f;
    mOffRoad = 0.0f;

    if (!IsAvailable()) {
        return;
    }
    const bool silent  = low == 0.0f && high == 0.0f;
    const bool changed = std::fabs(low - mSentLow) > kResendDelta || std::fabs(high - mSentHigh) > kResendDelta || (silent && (mSentLow != 0.0f || mSentHigh != 0.0f));
    if (changed || (!silent && GameTimeMs() - mSentAtMs > kResendMs)) {
        Send(low, high);
    }
}

void GamepadRumble::Send(float low, float high) {
    float gain = 1.f;
#ifdef __ANDROID__
    if (platform::IsMobileGamepad(gCurrentJoyIndex))
        gain = gControlsSettings.padRumble ? gControlsSettings.padStrength * .01f : 0.f;
#endif
    platform::JoystickRumble(low * gain, high * gain, !gain || (low == 0.0f && high == 0.0f) ? 0 : kHoldMs);
    mSentLow  = low;
    mSentHigh = high;
    mSentAtMs = GameTimeMs();
}
