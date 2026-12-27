#include "input/TouchControls.h"

#include "core/GameApp.h"
#include "core/LoadingState.h"
#include "game/core/TheGame.h"
#include "game/tasks/TaskInfo.h"
#include "game/tasks/viewer/Viewer.h"
#include "game/vehicle/Vehicle.h"
#include "game/vehicle/carv/CarVBase.h"
#include "graphics/DisplayState.h"
#include "input/ControlsSettings.h"
#include "input/InputDevices.h"
#include "input/InputManager.h"
#include "platform/Joystick.h"
#include "platform/TitanKeyboard.h"
#include "platform/Window.h"
#include "third_party/imgui/imgui.h"
#include "ui/hud/HudLayout.h"
#include "ui/menu/MenuControls.h"
#ifdef __ANDROID__
#include "input/MobilePadInput.h"
#include "ui/menu/ingame/InGameMenu.h"
#endif

#include <SDL3/SDL.h>
#include <algorithm>
#include <cfloat>
#include <cmath>

TouchControls gTouchControls;

namespace {

// Педаль под пальцем у нижнего края даёт этот ход, у верхнего - полный
constexpr float kPedalMinTravel = 0.35f;
// Касание короче кадра держит кнопку нажатой, пока опрос её не увидит
constexpr uint8 kTapFrames = 2;

// Нижний край полосы приборов в координатах окна: кадр может стоять в окне с полями
// и в других единицах, чем окно
float TopBarBottomInWindow(SDL_Window* window) {
    int32 width       = 0;
    int32 height      = 0;
    int32 pixelWidth  = 0;
    int32 pixelHeight = 0;
    SDL_GetWindowSize(window, &width, &height);
    SDL_GetWindowSizeInPixels(window, &pixelWidth, &pixelHeight);
    if (gDHeight <= 0 || pixelHeight <= 0) {
        return 0.0f;
    }
    const float frameTop    = gFrameViewHeight > 0 ? static_cast<float>(gFrameViewY) : 0.0f;
    const float frameHeight = gFrameViewHeight > 0 ? static_cast<float>(gFrameViewHeight) : static_cast<float>(pixelHeight);
    const float barBottom   = frameTop + static_cast<float>(GetTopBarBottom()) * frameHeight / static_cast<float>(gDHeight);
    return barBottom * static_cast<float>(height) / static_cast<float>(pixelHeight);
}

using C = touch::Control;
constexpr uint64 kDropDelay = 1000;

struct ControlDesc {
    const char* mLabel;
    int32 mPadButton;
    int32 mAction = -1;
};

constexpr ControlDesc kControls[] = {
    {"", -1}, {"ГАЗ", -1}, {"ТОРМОЗ", -1},
    {"+", platform::kPadButtonRightShoulder},
    {"−", platform::kPadButtonLeftShoulder},
    {"P", platform::kPadButtonSouth},
    {"", platform::kPadButtonEast},
    {"МОТОР", platform::kPadButtonWest, kActionStartEngine},
    {"", platform::kPadButtonDpadUp, kActionBeams},
    {"ДВОРНИКИ", platform::kPadButtonDpadDown, kActionWiper},
    {"СЦЕПКА", platform::kPadButtonDpadRight, kActionAttachTrailer},
    {"ПЕЙДЖЕР", platform::kPadButtonDpadLeft, kActionPagerNext},
    {"", platform::kPadButtonBack, kActionMap},
    {"", platform::kPadButtonNorth, kActionOutsideView},
    {"", platform::kPadButtonRightStick, kActionBuy},
    {"СБРОС 1 с", platform::kPadButtonLeftStick, kActionSell},
    {"", -1}, {"", -1}, {"", -1}, {"", -1},
    {"ЗЕРКАЛО", platform::kPadButtonStart, kActionTv},
    {"СТАТУС", platform::kPadButtonMisc1, kActionState},
    {"ФИРМА", platform::kPadButtonMisc2, kActionMyCompany},
    {"РАЦИЯ", platform::kPadButtonMisc3, kActionRadio},
    {"СОХРАНИТЬ", platform::kPadButtonMisc4, kActionQuickSave},
    {"Ноль", -1},
};
static_assert(sizeof(kControls) / sizeof(*kControls) == C::Count);

// Используем предложения текущего кадра, не повторяем поиск триггеров мира.
const char* ContextAction(Vehicle& veh) {
    if (!gTaskInfo) return nullptr;
    if (gTaskInfo->mService == TaskInfo::Service::Fuel) return "Заправка";
    if (gTaskInfo->mService == TaskInfo::Service::Repair) return "Сервис";
    switch (gTaskInfo->mPanelEvent) {
        case TaskInfo::kPanelTownOrder:
            if (gTaskInfo->mPanelParam % 100 == 0) return nullptr;
            [[fallthrough]];
        case TaskInfo::kPanelPresentCargo:
            return veh.GetCargoPickLoadCur() > veh.GetTrainCargoWeight() &&
                   veh.GetCargoVolumeCapacity() > veh.GetCargoVolume() ? "Взять груз" : nullptr;
        case TaskInfo::kPanelVehicleSale: return "Купить";
        case TaskInfo::kPanelHireDriver: return "Нанять";
        default: return nullptr;
    }
}

SDL_Window* Window() {
    return static_cast<SDL_Window*>(platform::MainWindowSdlWindow());
}

// Escape целиком, нажатием и отпусканием: пауза закрывает управление раньше,
// чем палец поднимется
void PushEscape() {
    SDL_Window* const window = Window();
    for (const bool down : {true, false}) {
        SDL_Event event {};
        event.type         = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        event.key.windowID = window ? SDL_GetWindowID(window) : 0;
        event.key.scancode = SDL_SCANCODE_ESCAPE;
        event.key.key      = SDLK_ESCAPE;
        event.key.down     = down;
        SDL_PushEvent(&event);
    }
}

} // namespace

void TouchControls::Init() {
#ifdef __ANDROID__
    // Устройство регистрируется один раз. Включение оверлея и выбор
    // раскладки не требуют перезапуска или пересоздания профиля водителя.
    platform::VirtualPadEnable(true);
    platform::ApplyTitanKeyboard();
#else
    platform::VirtualPadEnable(gControlsSettings.touch);
#endif
    ApplySettings();
}

void TouchControls::ApplySettings() {
    ReleaseAll();
    mEnabled = gControlsSettings.touch;
    mSwallowMouse = false;
    mOptions = {};
    mOptions.size = gControlsSettings.size;
    mOptions.pedalLeft = gControlsSettings.leftHanded;
    mOptions.gears = gControlsSettings.gears;
    mOptions.horn = gControlsSettings.horn;
    mOptions.handbrake = gControlsSettings.handbrake;
#if !defined(__ANDROID__) && !defined(SDL_PLATFORM_IOS)
    if (mEnabled) SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "1");
#endif
}

void TouchControls::StartMotion() {
    using Steer = ControlsSettings::Steer;
    const auto steer = gControlsSettings.steer;
    mOptions.steering = steer == Steer::Arrows ? touch::Steering::Arrows : touch::Steering::Wheel;
    if (steer != Steer::Gyro && steer != Steer::Tilt) return;
    if (!SDL_WasInit(SDL_INIT_SENSOR) && !SDL_InitSubSystem(SDL_INIT_SENSOR)) return;

    SDL_SetEventEnabled(SDL_EVENT_SENSOR_UPDATE, false);
    int count = 0;
    SDL_SensorID* ids = SDL_GetSensors(&count);
    for (int i = 0; ids && i < count; ++i) {
        const auto type = SDL_GetSensorTypeForID(ids[i]);
        if (!mAccel && type == SDL_SENSOR_ACCEL) mAccel = SDL_OpenSensor(ids[i]);
        if (!mGyro && type == SDL_SENSOR_GYRO && steer == Steer::Gyro) mGyro = SDL_OpenSensor(ids[i]);
    }
    SDL_free(ids);
    if (mGyro || mAccel) mOptions.steering = touch::Steering::Gyro;
    SDL_Log("Touch steering: gyroscope=%d accelerometer=%d", mGyro != nullptr, mAccel != nullptr);
}

void TouchControls::StopMotion() {
    if (mAccel) SDL_CloseSensor(mAccel);
    if (mGyro) SDL_CloseSensor(mGyro);
    mAccel = mGyro = nullptr;
    mLastSample = 0;
    mMotion = {};
}

float TouchControls::ReadSteering() {
    if (mOptions.steering == touch::Steering::Arrows) {
        return float(mHeld[C::Right]) - float(mHeld[C::Left]);
    }
    if (mOptions.steering != touch::Steering::Gyro) return mValue[C::Wheel];
    const uint64 now = SDL_GetTicksNS();
    const float dt = mLastSample ? float(now - mLastSample) * 1e-9f : 0;
    mLastSample = now;
    float gravity[3] {}, rate[3] {};
    if (mAccel) SDL_GetSensorData(mAccel, gravity, 3);
    const bool gyro = mGyro && SDL_GetSensorData(mGyro, rate, 3);
    return mMotion.Sample(dt, gravity[0], gravity[1], gravity[2], rate[2], gyro, gControlsSettings.turnAngle);
}

static bool AuxiliaryButtons() {
#ifdef __ANDROID__
    return platform::HasTouchScreen() && gControlsSettings.padOverlay && platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex);
#else
    return false;
#endif
}

bool TouchControls::IsVisible() const {
    if (!mFocused || IsGameLoading() || !gTheGame || !gViewerInstance || !gViewerInstance->mAttachedVehicle) {
        return false;
    }
    if (gGameApp.mInputScreen != gTheGame || gGameApp.mGamePause != 0) {
        return false;
    }
#ifdef __ANDROID__
    if (gPauseScreenshot && gMenuControls->IsAnyHudPanelOpen()) return false;
#endif
    return (mEnabled && IsTouchControlsRecord(gCurrentInputDevice)) || AuxiliaryButtons();
}

void TouchControls::UpdateLayout() {
    SDL_Window* const window = Window();
    if (!window) {
        return;
    }
    int32 width  = 0;
    int32 height = 0;
    SDL_GetWindowSize(window, &width, &height);
    SDL_Rect safe {0, 0, width, height};
    if (!SDL_GetWindowSafeArea(window, &safe) || safe.w <= 0 || safe.h <= 0) {
        safe = SDL_Rect {0, 0, width, height};
    }
    mWindowW = static_cast<float>(width);
    mWindowH = static_cast<float>(height);

    const float top = std::max(float(safe.y), TopBarBottomInWindow(window));
    const float heightLeft = safe.y + safe.h - top;
    if (heightLeft <= 0) return;
    Vehicle* veh = gViewerInstance->mAttachedVehicle;
    mOptions.cargo = veh->GetTrainCargoWeight() > 0;
    mOptions.engineOff = veh->mCarData && veh->mCarData->mCurrentEngineState != CarVBase::kEngineRunning;
    mOptions.tractor = veh->GetTowRole() == Vehicle::kTowTractor;
    mOptions.hitch = gTaskInfo && gTaskInfo->mPanelEvent == TaskInfo::kPanelSemitrailerPresent;
    mOptions.single = !gMenuControls->GetMultiplayerMode();
    mOffer = ContextAction(*veh);
    mOptions.offer = mOffer != nullptr;
    const auto area = touch::FitToHud({float(safe.x), top, float(safe.w), heightLeft}, mWindowW);
    mLayout.Build(area, mOptions);
    if (!mLayout.rect[C::Sell].w) mDropSince = 0;
}

void TouchControls::ReleaseAll() {
    StopMotion();
    for (auto& finger : mFingers) finger = {};
    for (int i = 0; i < C::Count; ++i) {
        mValue[i] = 0;
        mHeld[i] = false;
        mTapFrames[i] = 0;
    }
    mOptions.more = false;
    mDropSince = 0;
    if (mWasVisible) PushState();
    mWasVisible = false;
}

void TouchControls::PushState() {
    platform::VirtualPadSetAxis(platform::kPadAxisLeftX, mValue[C::Wheel]);
    platform::VirtualPadSetAxis(platform::kPadAxisRightTrigger, mValue[C::Gas]);
    platform::VirtualPadSetAxis(platform::kPadAxisLeftTrigger, mValue[C::Brake]);
    for (int i = 0; i < C::Count; ++i) {
        const int button = kControls[i].mPadButton;
        if (button < 0) continue;
        const bool held = i != C::Sell && mHeld[i] && mLayout.rect[i].w > 0;
        mPressed[i] = held || mTapFrames[i];
        if (!mOptions.auxiliary) platform::VirtualPadSetButton(static_cast<platform::GamepadButton>(button), mPressed[i]);
        if (mTapFrames[i]) --mTapFrames[i];
    }
}

#ifdef __ANDROID__
void TouchControls::MergeButtons(platform::JoystickState& state) const {
    if (!mWasVisible || !mOptions.auxiliary) return;
    for (int i = 0; i < C::Count; ++i) {
        if (mPressed[i] && kControls[i].mAction >= 0)
            mobile::PressCode(state, gMenuControls->GetAltBinding(kControls[i].mAction));
    }
}
#endif

void TouchControls::Update() {
    if (!IsVisible()) {
        if (mWasVisible) ReleaseAll();
        return;
    }
    const bool auxiliary = AuxiliaryButtons();
    if (mWasVisible && mOptions.auxiliary != auxiliary) ReleaseAll();
    mOptions.auxiliary = auxiliary;
    if (!mWasVisible && !auxiliary) StartMotion();
    mWasVisible = true;
    UpdateLayout();
    if (mDropSince && SDL_GetTicks() - mDropSince >= kDropDelay) {
        mTapFrames[C::Sell] = kTapFrames;
        mDropSince = 0;
        mOptions.more = false;
    }
    if (!auxiliary) mValue[C::Wheel] = ReadSteering();
    PushState();
}

int32 TouchControls::HitTest(float x, float y) const {
    return mLayout.Hit(x, y);
}

TouchControls::Finger* TouchControls::FindFinger(uint64 id) {
    for (Finger& finger : mFingers) {
        if (finger.mControl >= 0 && finger.mId == id) {
            return &finger;
        }
    }
    return nullptr;
}

void TouchControls::PressControl(int32 control, float x) {
    mHeld[control] = true;
    switch (control) {
        case C::Wheel: mSteerOriginX = x; break;
        case C::Pause: PushEscape(); break;
        case C::More: mOptions.more = !mOptions.more; break;
        case C::Sell: mDropSince = SDL_GetTicks(); break;
        case C::Center:
            mMotion = {};
            mLastSample = 0;
            break;
        default:
            if (kControls[control].mPadButton >= 0) mTapFrames[control] = kTapFrames;
            break;
    }
}

void TouchControls::MoveControl(Finger& finger, float x, float y) {
    // Палец переезжает между педалями или стрелками, не отрываясь.
    int32& id = finger.mControl;
    if (id == C::Gas || id == C::Brake || id == C::Left || id == C::Right) {
        const int other = id == C::Gas ? C::Brake : id == C::Brake ? C::Gas : id == C::Left ? C::Right : C::Left;
        if (!mHeld[other] && mLayout.rect[other].Contains(x, y)) {
            ReleaseControl(id);
            id = other;
            mHeld[id] = true;
        }
    }
    const auto& rect = mLayout.rect[id];
    if (id == C::Wheel) {
        mValue[id] = std::clamp((x - mSteerOriginX) / mLayout.travel, -1.0f, 1.0f);
    } else if (id == C::Gas || id == C::Brake) {
        const float travel = (rect.y + rect.h - y) / rect.h;
        mValue[id] = std::clamp(kPedalMinTravel + (1 - kPedalMinTravel) * travel, kPedalMinTravel, 1.0f);
    } else if (id == C::Sell && !rect.Contains(x, y)) {
        mDropSince = 0;
    }
}

void TouchControls::ReleaseControl(int32 control) {
    mHeld[control] = false;
    mValue[control] = 0;
    if (control == C::Sell) mDropSince = 0;
}

// Касание SDL сам дублирует мышью. Нажатие мыши в элементе управления и всё до
// её отпускания игре не уходит, иначе касание педали стало бы щелчком в игре.
bool TouchControls::HandleMouse(const void* event) {
    const SDL_Event& sdlEvent = *static_cast<const SDL_Event*>(event);
    switch (sdlEvent.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
            if (!mSwallowMouse && sdlEvent.button.button == SDL_BUTTON_LEFT && IsVisible() && HitTest(sdlEvent.button.x, sdlEvent.button.y) >= 0) {
                mSwallowMouse = true;
            }
            return mSwallowMouse;
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (mSwallowMouse && sdlEvent.button.button == SDL_BUTTON_LEFT) {
                mSwallowMouse = false;
                return true;
            }
            return mSwallowMouse;
        case SDL_EVENT_MOUSE_MOTION:
            if (mSwallowMouse) {
                return true;
            }
            // Движение к точке касания приходит раньше нажатия
            return sdlEvent.motion.which == SDL_TOUCH_MOUSEID && IsVisible() && HitTest(sdlEvent.motion.x, sdlEvent.motion.y) >= 0;
        default:
            return false;
    }
}

bool TouchControls::HandleEvent(const void* event) {
    const SDL_Event& sdlEvent = *static_cast<const SDL_Event*>(event);
    if (sdlEvent.type == SDL_EVENT_WINDOW_FOCUS_LOST || sdlEvent.type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
        mFocused = false;
        mSwallowMouse = false;
        ReleaseAll();
    } else if (sdlEvent.type == SDL_EVENT_WINDOW_FOCUS_GAINED || sdlEvent.type == SDL_EVENT_DID_ENTER_FOREGROUND) {
        mFocused = true;
    }
    if (!mEnabled && !AuxiliaryButtons()) return false;
    switch (sdlEvent.type) {
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        case SDL_EVENT_MOUSE_MOTION:
            return HandleMouse(event);
        case SDL_EVENT_FINGER_DOWN: {
            if (!IsVisible() || FindFinger(sdlEvent.tfinger.fingerID)) {
                return false;
            }
            const float x       = sdlEvent.tfinger.x * mWindowW;
            const float y       = sdlEvent.tfinger.y * mWindowH;
            const int32 control = HitTest(x, y);
            if (control < 0 || mHeld[control]) {
                return control >= 0;
            }
            for (Finger& finger : mFingers) {
                if (finger.mControl < 0) {
                    finger.mId      = sdlEvent.tfinger.fingerID;
                    finger.mControl = control;
                    PressControl(control, x);
                    MoveControl(finger, x, y);
                    break;
                }
            }
            return true;
        }
        case SDL_EVENT_FINGER_MOTION: {
            Finger* const finger = FindFinger(sdlEvent.tfinger.fingerID);
            if (!finger) {
                return false;
            }
            MoveControl(*finger, sdlEvent.tfinger.x * mWindowW, sdlEvent.tfinger.y * mWindowH);
            return true;
        }
        case SDL_EVENT_FINGER_UP:
        case SDL_EVENT_FINGER_CANCELED: {
            Finger* const finger = FindFinger(sdlEvent.tfinger.fingerID);
            if (!finger) {
                return false;
            }
            if (sdlEvent.type == SDL_EVENT_FINGER_CANCELED) mTapFrames[finger->mControl] = 0;
            ReleaseControl(finger->mControl);
            *finger = Finger {};
            return true;
        }
        default:
            return false;
    }
}

namespace {
struct Ink {
    int opacity = std::clamp(gControlsSettings.opacity, 20, 90);
    ImU32 dark = IM_COL32(6, 14, 9, opacity * 255 / 100);
    ImU32 line = IM_COL32(195, 220, 184, 40 + opacity * 2);
    ImU32 text = IM_COL32(244, 249, 229, 105 + opacity * 5 / 3);
    ImU32 amber = IM_COL32(255, 239, 117, 118 + opacity * 3 / 2);
    ImU32 green = IM_COL32(154, 246, 147, 140 + opacity * 5 / 4);
};

void Label(ImDrawList* list, ImFont* font, const touch::Rect& rect, const char* text, float maxSize, ImU32 color) {
    if (!font || !text || !*text) return;
    const float width = font->CalcTextSizeA(1, FLT_MAX, 0, text).x;
    const float size = std::min(maxSize, rect.w * 0.88f / width);
    const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0, text);
    const ImVec2 pos(rect.x + (rect.w - extent.x) * .5f, rect.y + (rect.h - extent.y) * .5f);
    list->AddText(font, size, pos, color, text);
}

void Plate(ImDrawList* d, const touch::Rect& r, float u, bool active, bool accent = false, bool menu = false) {
    const Ink ink;
    const ImVec2 a(r.x, r.y), b(r.x + r.w, r.y + r.h);
    const float curve = menu ? r.h*.39f : 3.2f * u;
    d->AddRectFilled(a, b, active ? ink.amber : ink.dark, curve);
    if (menu && !active) {
        d->AddRectFilled(a, b, IM_COL32(10, 28, 12, ink.opacity * 2), curve);
        d->AddLine({a.x+curve,a.y+u*.44f}, {b.x-curve,a.y+u*.44f}, ink.line, u*.18f);
    }
    d->AddRect(a, b, accent ? ink.amber : menu ? ink.green : ink.line, curve, 0, std::max(1.0f, u * (accent ? .36f : .19f)));
}
} // namespace

void TouchControls::DrawButton(ImFont* font, int32 id) {
    auto* d = ImGui::GetBackgroundDrawList();
    const auto& r = mLayout.rect[id];
    const float u = mLayout.unit;
    const Ink ink;
    const bool active = mHeld[id] && id != C::Sell;
    const bool accent = id == C::Buy || (id == C::Trailer && mOptions.hitch) ||
                        (id == C::Engine && mOptions.engineOff) || (id == C::More && mOptions.more);
    const bool menu = mOptions.more && id >= C::Engine && kControls[id].mLabel[0];
    Plate(d, r, u, active, accent, menu);
    const ImU32 c = active ? IM_COL32(14, 27, 16, 255) : accent || id == C::Sell ? ink.amber : menu ? ink.green : ink.text;
    auto p = [&](float x, float y) { return ImVec2(r.x + r.w/2 + x*u, r.y + r.h/2 + y*u); };
    auto line = [&](float x, float y, float X, float Y, float width = .55f) {
        d->AddLine(p(x,y), p(X,Y), c, width*u);
    };
    const char* label = kControls[id].mLabel;
    float size = menu ? 4.7f : 3.6f;
    switch (id) {
        case C::Pause:
            for (float x : {-1.35f, 1.35f}) d->AddRectFilled(p(x-.68f,-2.6f), p(x+.68f,2.6f), c, .36f*u);
            return;
        case C::More:
            if (mOptions.more) {
                line(-2,-2,2,2,.8f);
                line(-2,2,2,-2,.8f);
            } else {
                for (int i = -1; i <= 1; ++i) d->AddCircleFilled(p(2.45f*i,0), .76f*u, c);
            }
            return;
        case C::Map:
            for (int i = 0; i < 4; ++i) {
                const float x = 2*i - 3.0f, y = i%2 ? -.52f : .52f;
                line(x,y-2.45f,x,y+2.45f);
                if (i < 3) for (float h : {-2.45f,2.45f}) line(x,h+y,x+2,h-y);
            }
            return;
        case C::Camera:
            d->AddRect(p(-3.2f,-1.9f), p(3.2f,2.5f), c, u*.7f, 0, .56f*u);
            d->AddCircle(p(0,.3f), u*1.28f, c, 0, u*.52f);
            d->AddRectFilled(p(-1.5f,-3), p(1.5f,-1.9f), c, .4f*u);
            return;
        case C::Lights:
            d->PathArcTo(p(.3f,0), 2.65f*u, -1.57f, 1.57f);
            d->PathStroke(c, ImDrawFlags_Closed, .55f*u);
            for (int i = -1; i <= 1; ++i) line(-3.3f,i*1.6f+.5f,-.8f,i*1.6f);
            return;
        case C::Horn:
            line(-3.5f,-1.2f,-3.5f,1.2f);
            line(.7f,-3.1f,.7f,3.1f);
            for (int i : {-1,1}) {
                line(-3.5f,i*1.2f,-1.6f,i*1.2f);
                line(-1.6f,i*1.2f,.7f,i*3.1f);
            }
            for (int i : {2, 4}) {
                d->PathArcTo(p(.2f,0), i*u, -.68f, .68f);
                d->PathStroke(c, 0, .52f*u);
            }
            return;
        case C::Handbrake:
            d->AddCircle(p(0,0), 3.1f*u, c, 0, .52f*u);
            for (float a : {0.0f, 3.14159f}) {
                d->PathArcTo(p(0,0), 4.3f*u, a-.72f, a+.72f);
                d->PathStroke(c, 0, .5f*u);
            }
            size = 5.2f;
            break;
        case C::Left:
        case C::Right: {
            const float dx = id == C::Left ? -2.0f : 2.0f;
            line(-dx,-4,dx,0,1.4f);
            line(dx,0,-dx,4,1.4f);
            return;
        }
        case C::Buy:
            label = mOffer;
            size = 4.6f;
            break;
        case C::Sell:
            if (mDropSince) {
                const float t = std::min(1.0f, float(SDL_GetTicks() - mDropSince) / kDropDelay);
                d->AddRectFilled({r.x+u,r.y+r.h-1.6f*u}, {r.x+u+(r.w-2*u)*t,r.y+r.h-.8f*u}, ink.amber, u*.4f);
            }
            break;
        case C::GearUp:
        case C::GearDown:
            if (gViewerInstance->mAttachedVehicle->mCarData && gViewerInstance->mAttachedVehicle->mCarData->mIsAutoGearbox) {
                label = id == C::GearUp ? "D" : "R";
                size = 6.0f;
            } else {
                line(-2.2f,0,2.2f,0,.7f);
                if (id == C::GearUp) line(0,-2.2f,0,2.2f,.7f);
                return;
            }
            break;
    }
    Label(d, font, r, label, size*u, c);
}

void TouchControls::DrawPedal(ImFont* font, int32 id) {
    auto* d = ImGui::GetBackgroundDrawList();
    const auto& r = mLayout.rect[id];
    const float u = mLayout.unit;
    const Ink ink;
    Plate(d, r, u, false);
    const auto tint = id == C::Gas ? IM_COL32(75, 227, 186, 168) : IM_COL32(255, 104, 85, 180);
    if (mValue[id] > 0) {
        d->PushClipRect({r.x, r.y + r.h * (1 - mValue[id])}, {r.x + r.w, r.y + r.h}, true);
        d->AddRectFilled({r.x, r.y}, {r.x + r.w, r.y + r.h}, tint, 3.2f*u);
        d->PopClipRect();
    }
    const float x = r.x + r.w/2;
    for (float y = 3.6f*u; y < r.h-8*u; y += 3*u) {
        d->AddRectFilled({x-4*u, r.y+y}, {x+4*u, r.y+y+.72f*u}, y < 4*u ? tint : ink.line, .36f*u);
    }
    Label(d, font, {r.x,r.y+r.h-8*u,r.w,6*u}, kControls[id].mLabel, 4.7f*u, ink.text);
}

void TouchControls::DrawSteer(ImFont* font) {
    const bool gyro = mOptions.steering == touch::Steering::Gyro;
    const auto& r = mLayout.rect[gyro ? C::Center : C::Wheel];
    if (!r.w) return;
    auto* d = ImGui::GetBackgroundDrawList();
    const Ink ink;
    const ImVec2 center(r.x+r.w/2, r.y+r.h/2);
    const float radius = r.w*.43f;
    const float angle = mValue[C::Wheel] * 1.65f;
    auto point = [&](float offset, float f) {
        return ImVec2(center.x + radius*f*std::sin(angle+offset), center.y - radius*f*std::cos(angle+offset));
    };
    d->AddCircleFilled(center, radius, IM_COL32(12,21,30,ink.opacity));
    for (float a : {-1.43f, 1.43f, 3.14159f}) {
        d->AddLine(center,point(a,1),ink.dark,radius*.24f);
        d->AddLine(center,point(a,.88f),ink.line,radius*.055f);
    }
    d->AddCircle(center, radius, ink.dark, 80, radius*.28f);
    d->AddCircle(center, radius*1.13f, ink.line, 80, radius*.024f);
    d->AddCircle(center, radius*.86f, ink.line, 80, radius*.024f);
    d->AddLine(point(0,.84f), point(0,1.15f), ink.amber, radius*.18f);
    d->AddCircleFilled(center, radius*.38f, ink.dark);
    d->AddCircle(center, radius*.38f, mHeld[C::Wheel] ? ink.amber : ink.line, 36, radius*.03f);
    if (gyro) {
        Label(d,font,r,mGyro ? "0°" : "0", radius*.52f, ink.text);
    } else {
        d->AddCircleFilled(center, radius*.09f, ink.amber);
    }
}

void TouchControls::Draw(ImFont* font) {
    if (!mWasVisible || !IsVisible()) return;
    if (!mOptions.auxiliary) {
        DrawSteer(font);
        DrawPedal(font, C::Gas);
        DrawPedal(font, C::Brake);
    }
    for (int id = C::GearUp; id < C::Count; ++id) {
        if (mLayout.rect[id].w && id != C::Center) DrawButton(font, id);
    }
}
