#pragma once
#include "core/IntTypes.h"
#include "input/TouchLayout.h"

struct ImFont;
struct SDL_Sensor;
namespace platform { struct JoystickState; }

// Экранное управление для сенсорного экрана: руль, педали и кнопки поверх
// кадра. Игре оно видно виртуальным геймпадом platform::kVirtualPadName с его
// раскладкой привязок; показывается только за рулём, когда этот геймпад -
// выбранное устройство ввода.
class TouchControls {
public:
    // Включение и руль - gControlsSettings. Зовётся до перечисления джойстиков
    void Init();
    void ApplySettings();
    // Раз в кадр до опроса устройства ввода
    void Update();
    // event - SDL_Event; true - событие забрало экранное управление
    bool HandleEvent(const void* event);
    // Видно ли управление сейчас (условие проверяется заново)
    bool IsVisible() const;
#ifdef __ANDROID__
    void MergeButtons(platform::JoystickState& state) const;
#endif
    // Внутри кадра imgui
    void Draw(ImFont* font);

private:
    struct Finger {
        uint64 mId     = 0;
        int32 mControl = -1;
    };
    static constexpr int32 kMaxFingers = 10;

    void UpdateLayout();
    void ReleaseAll();
    void PushState();
    int32 HitTest(float x, float y) const;
    Finger* FindFinger(uint64 id);
    void PressControl(int32 control, float x);
    void MoveControl(Finger& finger, float x, float y);
    void ReleaseControl(int32 control);
    bool HandleMouse(const void* event);
    void StartMotion();
    void StopMotion();
    float ReadSteering();
    void DrawButton(ImFont* font, int32 control);
    void DrawPedal(ImFont* font, int32 control);
    void DrawSteer(ImFont* font);

    touch::Options mOptions;
    touch::Layout mLayout;
    touch::MotionSteering mMotion;
    bool mEnabled = false;
    bool mWasVisible = false;
    bool mSwallowMouse = false;
    bool mFocused = true;
    SDL_Sensor* mAccel = nullptr;
    SDL_Sensor* mGyro = nullptr;
    uint64 mLastSample = 0;
    uint64 mDropSince = 0;
    const char* mOffer = nullptr;
    float mWindowW = 0, mWindowH = 0;
    float mSteerOriginX = 0;

    float mValue[touch::Count] {};
    bool mHeld[touch::Count] {};
    bool mPressed[touch::Count] {};
    uint8 mTapFrames[touch::Count] {};
    Finger mFingers[kMaxFingers];
};

extern TouchControls gTouchControls;
