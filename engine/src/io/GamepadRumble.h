#pragma once
#include "core/common.h"

// Вибрация геймпада по тем же сигналам, из которых Viewer строит force
// feedback руля. Увод и покрытие задаются заново каждый кадр Viewer,
// удары действуют ограниченное время. Update смешивает их в два мотора.
class GamepadRumble {
public:
    // Выбрано устройство-геймпад с вибрацией
    static bool IsAvailable();

    // Увод руля от бокового проскальзывания колёс, -1..1
    void SetSlip(float force) { mSlip = force; }
    // Импульсы при пробое подвески передних колёс, Н·с. Масса в кг.
    void SuspensionHit(int32 left, int32 right, float mass);
    // Гравий и бездорожье: амплитуда вибрации offRoad, 0..0.5
    void SetOffRoad(float magnitude) { mOffRoad = magnitude; }
    // Удар: сила 0..1 на durationSec секунд
    void Impact(float force, float durationSec);
    // FFB-команды паузы и продолжения
    void SetPaused(bool paused);

    // active == 0 - force feedback сейчас выключен, моторы гаснут
    void Update(int32 active);

private:
    void Send(float low, float high);

    float mSlip         = 0.0f;
    float mBump         = 0.0f;
    double mBumpEndMs   = 0.0;
    float mOffRoad      = 0.0f;
    float mImpact       = 0.0f;
    double mImpactEndMs = 0.0;
    bool mPaused        = false;
    float mSentLow      = 0.0f;
    float mSentHigh     = 0.0f;
    double mSentAtMs    = 0.0;
};

extern GamepadRumble gGamepadRumble;
