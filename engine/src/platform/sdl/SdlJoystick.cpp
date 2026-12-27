#include "core/Log.h"
#include "platform/Joystick.h"
#include "platform/sdl/SdlJoystickInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef __ANDROID__
#include <atomic>
#include <jni.h>

// Встроенная SDL3 вызывает эту же функцию раз в три секунды из
// ANDROID_JoystickDetect. По уведомлению Android делаем опрос сразу.
extern "C" void Android_JNI_PollInputDevices();
static std::atomic<bool> sInputDevicesChanged {false};
extern "C" JNIEXPORT void JNICALL Java_com_king_enhanced_MainActivity_inputDevicesChanged(JNIEnv*, jclass) {
    sInputDevicesChanged.store(true);
}
#endif

namespace platform {

static_assert(kPadAxisCount == SDL_GAMEPAD_AXIS_COUNT);
static_assert(kPadButtonCount == SDL_GAMEPAD_BUTTON_COUNT);
static_assert(kPadButtonSouth == SDL_GAMEPAD_BUTTON_SOUTH && kPadButtonDpadUp == SDL_GAMEPAD_BUTTON_DPAD_UP);
static_assert(kPadButtonTouchpad == SDL_GAMEPAD_BUTTON_TOUCHPAD && kPadButtonMisc6 == SDL_GAMEPAD_BUTTON_MISC6);
static_assert(kPadAxisLeftTrigger == SDL_GAMEPAD_AXIS_LEFT_TRIGGER && kPadAxisRightTrigger == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);

namespace {

struct SdlDevice {
    SDL_JoystickID mId;
    JoystickInfo mInfo;
    int32 mAxisCount;
    bool mVirtual;
};

bool sInitialized = false;
SdlDevice sDevices[kJoyMaxDevices];
int32 sDeviceCount = 0;

int32 sSelected          = -1;
SDL_Joystick* sJoystick  = nullptr;
SDL_Gamepad* sGamepad    = nullptr;
#ifdef __ANDROID__
int32 sMobileSlot = -1;
SDL_Gamepad* sMobilePad = nullptr;
bool sMobileRumble = false;
uint64 sNextScan = 0;
#endif
SDL_Haptic* sHaptic      = nullptr;
uint32 sHapticGeneration = 0;
JoystickSelectParams sParams {};

bool sVirtualEnabled = false;
float sVirtualAxis[kPadAxisCount] {};
bool sVirtualButtons[kPadButtonCount] {};

void LogSdlError(const char* what) {
    char text[300];
    std::snprintf(text, sizeof(text), "\nJOYSTICK(SDL): %s failed - %s", what, SDL_GetError());
    WriteLogLine(text);
}

void CopyName(char* dest, const char* source) {
    std::strncpy(dest, source ? source : "", kJoyNameLength - 1);
    dest[kJoyNameLength - 1] = '\0';
}

// Бэкенды джойстиков SDL - по умолчанию: геймпады идут через XInput, RawInput и
// HIDAPI (именованные кнопки, вибрация), рули и прочее - через DirectInput с его
// force feedback. HIDAPI-драйвер рулей Logitech на Windows SDL сам держит
// выключенным: hid.dll не шлёт их короткие отчёты и FFB ломается.
void SetJoystickHints() {
#ifdef __ANDROID__
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "0");
#else
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
#endif
}

JoyDeviceKind KindFromSdlType(SDL_JoystickType type) {
    switch (type) {
        case SDL_JOYSTICK_TYPE_WHEEL:
            return JoyDeviceKind::Wheel;
        case SDL_JOYSTICK_TYPE_GAMEPAD:
            return JoyDeviceKind::Gamepad;
        case SDL_JOYSTICK_TYPE_UNKNOWN:
            return JoyDeviceKind::Unknown;
        default:
            return JoyDeviceKind::Joystick;
    }
}

// Раскладка SDL_Gamepad годится всему, кроме рулей и авиа-устройств: у них
// педали и рычаги - отдельные оси, которые раскладка геймпада сливает в курки
bool OpensAsGamepad(SDL_JoystickID id) {
    if (!SDL_IsGamepad(id)) {
        return false;
    }
    const SDL_JoystickType type = SDL_GetJoystickTypeForID(id);
    return type != SDL_JOYSTICK_TYPE_WHEEL && type != SDL_JOYSTICK_TYPE_FLIGHT_STICK && type != SDL_JOYSTICK_TYPE_THROTTLE;
}

void DescribeGamepad(SdlDevice& device, SDL_Gamepad* gamepad) {
    JoystickInfo& info = device.mInfo;
    info.mKind         = JoyDeviceKind::Gamepad;
    info.mHasRumble    = SDL_GetBooleanProperty(SDL_GetGamepadProperties(gamepad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
    int32 buttons      = 0;
    for (int32 button = 0; button < kPadButtonCount; ++button) {
        buttons += SDL_GamepadHasButton(gamepad, static_cast<SDL_GamepadButton>(button)) ? 1 : 0;
    }
    info.mNumAxes     = static_cast<uint16>(kPadAxisCount);
    info.mNumButtons  = static_cast<uint16>(buttons);
    device.mAxisCount = 0;
}

// Ось SDL i занимает слот i; слоты за восьмым игре не видны
void DescribeJoystick(SdlDevice& device, SDL_Joystick* joystick) {
    JoystickInfo& info = device.mInfo;
    const int32 axes   = std::max(SDL_GetNumJoystickAxes(joystick), 0);
    const int32 hats   = std::max(SDL_GetNumJoystickHats(joystick), 0);
    info.mKind         = KindFromSdlType(SDL_GetJoystickType(joystick));
    if (info.mKind == JoyDeviceKind::Gamepad) {
        info.mKind = JoyDeviceKind::Joystick;
    }
    device.mAxisCount = std::min(axes, kJoyAxisCount);
    for (int32 slot = 0; slot < device.mAxisCount; ++slot) {
        info.mAxisPresent[slot] = true;
    }
    info.mNumAxes          = static_cast<uint16>(device.mAxisCount);
    info.mNumButtons       = static_cast<uint16>(std::max(SDL_GetNumJoystickButtons(joystick), 0));
    info.mNumPovs          = static_cast<uint16>(std::min(hats, kJoyPovCount));
    info.mNumSliders       = static_cast<uint16>(std::clamp(device.mAxisCount - 6, 0, 2));
    info.mHasForceFeedback = SDL_IsJoystickHaptic(joystick);
    if (axes > kJoyAxisCount) {
        char text[200];
        std::snprintf(text, sizeof(text), "\nJOYSTICK(SDL): %d axes, only the first %d can be bound", axes, kJoyAxisCount);
        WriteLogLine(text);
    }
}

bool DescribeDevice(SdlDevice& device) {
    JoystickInfo& info = device.mInfo;
    info               = JoystickInfo {};
    CopyName(info.mProductName, SDL_GetJoystickNameForID(device.mId));
    CopyName(info.mInstanceName, info.mProductName);
    info.mHasKnownSubtype = SDL_GetJoystickTypeForID(device.mId) != SDL_JOYSTICK_TYPE_UNKNOWN;

    if (OpensAsGamepad(device.mId)) {
        SDL_Gamepad* const gamepad = SDL_OpenGamepad(device.mId);
        if (!gamepad) {
            LogSdlError("SDL_OpenGamepad");
            return false;
        }
        DescribeGamepad(device, gamepad);
        SDL_CloseGamepad(gamepad);
        return true;
    }
    SDL_Joystick* const joystick = SDL_OpenJoystick(device.mId);
    if (!joystick) {
        LogSdlError("SDL_OpenJoystick");
        return false;
    }
    DescribeJoystick(device, joystick);
    SDL_CloseJoystick(joystick);
    return true;
}

const char* KindName(JoyDeviceKind kind) {
    switch (kind) {
        case JoyDeviceKind::Joystick:
            return "joystick";
        case JoyDeviceKind::Wheel:
            return "wheel";
        case JoyDeviceKind::Gamepad:
            return "gamepad";
        default:
            return "unknown";
    }
}

void AddPadSlot(const char* name, bool isVirtual) {
    if (sDeviceCount >= kJoyMaxDevices) {
        return;
    }
    SdlDevice& device  = sDevices[sDeviceCount];
    device             = SdlDevice {};
    device.mVirtual    = isVirtual;
    JoystickInfo& info = device.mInfo;
    info.mKind         = JoyDeviceKind::Gamepad;
    CopyName(info.mProductName, name);
    CopyName(info.mInstanceName, name);
    info.mNumAxes    = static_cast<uint16>(kPadAxisCount);
    info.mNumButtons = static_cast<uint16>(kPadButtonCount);
    char text[200];
    std::snprintf(text, sizeof(text), "\nJOYSTICK(SDL): #%d \"%s\" gamepad slot", sDeviceCount, info.mInstanceName);
    WriteLogLine(text);
    ++sDeviceCount;
}

void PollVirtual(JoystickState* state) {
    for (int32 i = 0; i < kJoyPovCount; ++i) {
        state->mPov[i] = 0xFFFFFFFF;
    }
    const float range = static_cast<float>(sParams.mAxisRange);
    for (int32 axis = 0; axis < kPadAxisCount; ++axis) {
        state->mPadAxis[axis] = static_cast<int32>(std::lround(sVirtualAxis[axis] * range));
    }
    for (int32 button = 0; button < kPadButtonCount; ++button) {
        state->mPadButtons[button] = sVirtualButtons[button] ? JoystickState::kButtonDown : 0;
    }
}

SDL_Gamepad* SelectedPad() {
#ifdef __ANDROID__
    if (IsMobileGamepad(sSelected)) return sMobilePad;
#endif
    return sGamepad;
}

void CloseSelected() {
    if (sHaptic) {
        SDL_CloseHaptic(sHaptic);
        sHaptic = nullptr;
        ++sHapticGeneration;
    }
    if (auto* pad = SelectedPad()) SDL_RumbleGamepad(pad, 0, 0, 0);
    if (sGamepad) {
        SDL_CloseGamepad(sGamepad);
        sGamepad = nullptr;
    } else if (sJoystick) {
        SDL_CloseJoystick(sJoystick);
    }
    sJoystick = nullptr;
    sSelected = -1;
}

bool OpenSelected(int32 index) {
    const SdlDevice& device = sDevices[index];
#ifdef __ANDROID__
    if (index == sMobileSlot) return true;
#endif
    if (device.mVirtual) {
        return true;
    }
    if (device.mInfo.mKind == JoyDeviceKind::Gamepad) {
        sGamepad = SDL_OpenGamepad(device.mId);
        if (!sGamepad) {
            LogSdlError("SDL_OpenGamepad");
            return false;
        }
        sJoystick = SDL_GetGamepadJoystick(sGamepad);
        return true;
    }

    sJoystick = SDL_OpenJoystick(device.mId);
    if (!sJoystick) {
        LogSdlError("SDL_OpenJoystick");
        return false;
    }
    if (!SDL_IsJoystickHaptic(sJoystick)) {
        return true;
    }
    sHaptic = SDL_OpenHapticFromJoystick(sJoystick);
    if (!sHaptic) {
        LogSdlError("SDL_OpenHapticFromJoystick");
        return true;
    }
    const uint32 features = SDL_GetHapticFeatures(sHaptic);
    if (features & SDL_HAPTIC_GAIN) {
        SDL_SetHapticGain(sHaptic, 100);
    }
    char text[200];
    std::snprintf(text,
        sizeof(text),
        "\nJOYSTICK(SDL): haptic features=%08X effects=%d playing=%d axes=%d",
        features,
        SDL_GetMaxHapticEffects(sHaptic),
        SDL_GetMaxHapticEffectsPlaying(sHaptic),
        SDL_GetNumHapticAxes(sHaptic));
    WriteLogLine(text);
    return true;
}

// Ход оси DirectInput: внутри мёртвой зоны центр, остаток растягивается до
// полного диапазона
int32 ScaleAxis(int16 raw, int32 deadZone, int32 range) {
    const float value     = (static_cast<float>(raw) + 0.5f) / 32767.5f;
    const float magnitude = std::fabs(value);
    const float zone      = static_cast<float>(std::clamp(deadZone, 0, 10000)) / 10000.0f;
    if (magnitude <= zone || zone >= 1.0f) {
        return 0;
    }
    const float stretched = std::min((magnitude - zone) / (1.0f - zone), 1.0f);
    const int32 result    = static_cast<int32>(std::lround(stretched * static_cast<float>(range)));
    return value < 0.0f ? -result : result;
}

int32 ScaleGamepadAxis(int16 raw, int32 range) {
    const float value = std::clamp(static_cast<float>(raw) / 32767.0f, -1.0f, 1.0f);
    return static_cast<int32>(std::lround(value * static_cast<float>(range)));
}

// Сотые доли градуса по часовой от "вверх"
uint32 HatToPov(uint8 hat) {
    switch (hat) {
        case SDL_HAT_UP:
            return 0;
        case SDL_HAT_RIGHTUP:
            return 4500;
        case SDL_HAT_RIGHT:
            return 9000;
        case SDL_HAT_RIGHTDOWN:
            return 13500;
        case SDL_HAT_DOWN:
            return 18000;
        case SDL_HAT_LEFTDOWN:
            return 22500;
        case SDL_HAT_LEFT:
            return 27000;
        case SDL_HAT_LEFTUP:
            return 31500;
        default:
            return 0xFFFFFFFF;
    }
}

void PollGamepad(SDL_Gamepad* pad, JoystickState* state) {
    for (int32 i = 0; i < kJoyPovCount; ++i) {
        state->mPov[i] = 0xFFFFFFFF;
    }
    for (int32 axis = 0; axis < kPadAxisCount; ++axis) {
        state->mPadAxis[axis] = ScaleGamepadAxis(SDL_GetGamepadAxis(pad, static_cast<SDL_GamepadAxis>(axis)), sParams.mAxisRange);
    }
    for (int32 button = 0; button < kPadButtonCount; ++button) {
        state->mPadButtons[button] = SDL_GetGamepadButton(pad, static_cast<SDL_GamepadButton>(button)) ? JoystickState::kButtonDown : 0;
    }
}

void PollJoystick(JoystickState* state) {
    const SdlDevice& device = sDevices[sSelected];
    int32 axes[kJoyAxisCount];
    for (int32 slot = 0; slot < kJoyAxisCount; ++slot) {
        axes[slot] = slot < device.mAxisCount ? ScaleAxis(SDL_GetJoystickAxis(sJoystick, slot), sParams.mDeadZone[slot], sParams.mAxisRange) : 0;
    }
    for (int32 i = 0; i < 6; ++i) {
        state->mAxis[i] = axes[i];
    }
    state->mSlider[0] = axes[kJoyAxisSlider0];
    state->mSlider[1] = axes[kJoyAxisSlider1];

    const int32 hats = SDL_GetNumJoystickHats(sJoystick);
    for (int32 i = 0; i < kJoyPovCount; ++i) {
        state->mPov[i] = i < hats ? HatToPov(SDL_GetJoystickHat(sJoystick, i)) : 0xFFFFFFFF;
    }
    const int32 buttons = SDL_GetNumJoystickButtons(sJoystick);
    for (int32 i = 0; i < kJoyButtonCount; ++i) {
        state->mButtons[i] = i < buttons && SDL_GetJoystickButton(sJoystick, i) ? JoystickState::kButtonDown : 0;
    }
}

} // namespace

SDL_Haptic* SdlJoystickHaptic() {
    return sHaptic;
}

uint32 SdlJoystickHapticGeneration() {
    return sHapticGeneration;
}

JoyResultKind ClassifyJoystickResult(int32 result) {
    switch (result) {
        case kJoyResultOk:
            return JoyResultKind::Ok;
        case kSdlResultFalse:
            return JoyResultKind::False;
        case kJoyResultInvalidParam:
            return JoyResultKind::InvalidParam;
        case kJoyResultNotInitialized:
            return JoyResultKind::NotInitialized;
        case kSdlResultNotFound:
            return JoyResultKind::NotFound;
        case kSdlResultUnsupported:
            return JoyResultKind::Unsupported;
        default:
            return JoyResultKind::Other;
    }
}

#ifdef __ANDROID__
bool IsMobileGamepad(int32 index) {
    return index >= 0 && index == sMobileSlot;
}

uint32 MobileGamepadId() {
    return sMobilePad ? SDL_GetGamepadID(sMobilePad) : 0;
}

const char* MobileGamepadName() {
    return sMobilePad ? SDL_GetGamepadName(sMobilePad) : nullptr;
}

bool MobileGamepadHasRumble() {
    return sMobilePad && sMobileRumble;
}

bool TestMobileRumble(float level, uint32 durationMs) {
    if (!MobileGamepadHasRumble()) return false;
    const auto value = static_cast<Uint16>(std::lround(std::clamp(level, 0.f, 1.f) * 65535.f));
    return SDL_RumbleGamepad(sMobilePad, value, value, durationMs);
}

void RefreshMobileGamepad() {
    if (!sInitialized) return;
    const bool changed = sInputDevicesChanged.exchange(false);
    if (changed) Android_JNI_PollInputDevices();
    SDL_UpdateJoysticks();
    if (sMobilePad) {
        if (SDL_GamepadConnected(sMobilePad)) return;
        SDL_Log("Android gamepad disconnected");
        SDL_CloseGamepad(sMobilePad);
        sMobilePad = nullptr;
        sNextScan = 0;
    }
    const uint64 now = SDL_GetTicks();
    if (!changed && now < sNextScan) return;
    sNextScan = now + 500;
    int count = 0;
    SDL_JoystickID* pads = SDL_GetGamepads(&count);
    for (int i = 0; pads && i < count; ++i) {
        if (!OpensAsGamepad(pads[i])) continue;
        SDL_Gamepad* pad = SDL_OpenGamepad(pads[i]);
        if (!pad) continue;
        // Пульты Android TV с одной крестовиной не должны убирать руль.
        if (!SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFTX) || !SDL_GamepadHasButton(pad, SDL_GAMEPAD_BUTTON_SOUTH)) {
            SDL_CloseGamepad(pad);
            continue;
        }
        sMobilePad = pad;
        sMobileRumble = SDL_GetBooleanProperty(SDL_GetGamepadProperties(pad), SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
        SDL_Log("Android gamepad connected: %s (%04x:%04x) LT=%d RT=%d rumble=%d", SDL_GetGamepadName(pad),
                SDL_GetGamepadVendor(pad), SDL_GetGamepadProduct(pad),
                SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER), SDL_GamepadHasAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER),
                sMobileRumble);
        break;
    }
    SDL_free(pads);
}
#endif

int32 JoystickInit() {
    JoystickShutdown();

    WriteLogLine("\nSDL_InitSubSystem(GAMEPAD|HAPTIC)...");
    SetJoystickHints();
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC)) {
        LogSdlError("SDL_InitSubSystem");
        return kJoyResultFail;
    }
    sInitialized = true;
    // Оси читаем снимком. На Android ниже оставляем события для коротких нажатий.
    SDL_SetJoystickEventsEnabled(false);
    SDL_SetGamepadEventsEnabled(false);
#ifdef __ANDROID__
    // Не терять короткие нажатия между двумя игровыми кадрами.
    SDL_SetEventEnabled(SDL_EVENT_JOYSTICK_BUTTON_DOWN, true);
    SDL_SetEventEnabled(SDL_EVENT_JOYSTICK_BUTTON_UP, true);
    SDL_SetEventEnabled(SDL_EVENT_JOYSTICK_HAT_MOTION, true);
    SDL_SetEventEnabled(SDL_EVENT_GAMEPAD_BUTTON_DOWN, true);
    RefreshMobileGamepad();
#endif
    WriteLogLine("OK");

    int32 count               = 0;
    SDL_JoystickID* const ids = SDL_GetJoysticks(&count);
    if (!ids) {
        LogSdlError("SDL_GetJoysticks");
        count = 0;
    }
    for (int32 i = 0; i < count && sDeviceCount < kJoyMaxDevices; ++i) {
#ifdef __ANDROID__
        if (OpensAsGamepad(ids[i]) || sDeviceCount >= kJoyMaxDevices - 2) continue;
#endif
        SdlDevice& device = sDevices[sDeviceCount];
        device.mId        = ids[i];
        device.mVirtual   = false;
        if (!DescribeDevice(device)) {
            continue;
        }
        const char* const path = SDL_GetJoystickPathForID(device.mId);
        char text[700];
        std::snprintf(text,
            sizeof(text),
            "\nJOYSTICK(SDL): #%d \"%s\" %s path=\"%s\" vid=%04X pid=%04X axes=%d buttons=%d povs=%d ffb=%d rumble=%d",
            sDeviceCount,
            device.mInfo.mInstanceName,
            KindName(device.mInfo.mKind),
            path ? path : "",
            SDL_GetJoystickVendorForID(device.mId),
            SDL_GetJoystickProductForID(device.mId),
            device.mInfo.mNumAxes,
            device.mInfo.mNumButtons,
            device.mInfo.mNumPovs,
            device.mInfo.mHasForceFeedback ? 1 : 0,
            device.mInfo.mHasRumble ? 1 : 0);
        WriteLogLine(text);
        ++sDeviceCount;
    }
    SDL_free(ids);
    if (sVirtualEnabled) AddPadSlot(kVirtualPadName, true);
#ifdef __ANDROID__
    sMobileSlot = sDeviceCount;
    AddPadSlot("Android Gamepad", false);
#endif
    return kJoyResultOk;
}

void JoystickShutdown() {
    CloseSelected();
#ifdef __ANDROID__
    if (sMobilePad) SDL_CloseGamepad(sMobilePad);
    sMobilePad = nullptr;
    sMobileSlot = -1;
    sNextScan = 0;
#endif
    sDeviceCount = 0;
    if (sInitialized) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD | SDL_INIT_HAPTIC);
        sInitialized = false;
    }
}

int32 JoystickGetCount() {
    return sDeviceCount;
}

const JoystickInfo& JoystickGetInfo(int32 index) {
    return sDevices[index].mInfo;
}

bool JoystickIsSelected() {
    return sSelected >= 0;
}

int32 JoystickSelect(int32 index, const JoystickSelectParams& params, JoystickSelectResult* result) {
    if (index < 0 || index >= sDeviceCount) {
        return kJoyResultInvalidParam;
    }
    // Повторный выбор того же устройства не закрывает его: эффекты остаются живыми
    if (index != sSelected) {
        CloseSelected();
        if (!OpenSelected(index)) {
            CloseSelected();
            return kJoyResultFail;
        }
        sSelected = index;
    }

    sParams = params;
    for (int32 slot = 0; slot < kJoyAxisCount; ++slot) {
        result->mAxisUsable[slot] = slot < sDevices[index].mAxisCount;
    }
    // Исходную автоцентровку SDL прочитать не даёт; у DirectInput она по
    // умолчанию включена, её и возвращают на выходе
    result->mAutoCenter = true;
    return kJoyResultOk;
}

int32 JoystickAcquire(bool acquire) {
    if (sSelected < 0) {
        return kJoyResultNotInitialized;
    }
    if (!acquire) {
        if (sHaptic) {
            SDL_StopHapticEffects(sHaptic);
        }
        if (auto* pad = SelectedPad()) {
            SDL_RumbleGamepad(pad, 0, 0, 0);
        }
    }
    return kJoyResultOk;
}

int32 JoystickPoll(JoystickState* state) {
    if (sSelected < 0) {
        return kJoyResultNotInitialized;
    }
    if (sDevices[sSelected].mVirtual) {
        PollVirtual(state);
        return kJoyResultOk;
    }
#ifdef __ANDROID__
    if (sSelected == sMobileSlot) {
        if (sMobilePad) PollGamepad(sMobilePad, state);
        else *state = {};
        return kJoyResultOk;
    }
#endif
    SDL_UpdateJoysticks();
    if (!SDL_JoystickConnected(sJoystick)) {
        return kJoyResultFail;
    }
    if (sGamepad) {
        PollGamepad(sGamepad, state);
    } else {
        PollJoystick(state);
    }
    return kJoyResultOk;
}

int32 JoystickRumble(float low, float high, uint32 durationMs) {
    auto* pad = SelectedPad();
    if (!pad) {
        return kJoyResultNotInitialized;
    }
    const auto toMotor = [](float value) {
        return static_cast<Uint16>(std::lround(std::clamp(value, 0.0f, 1.0f) * 65535.0f));
    };
    if (!SDL_RumbleGamepad(pad, toMotor(low), toMotor(high), durationMs)) {
        return kSdlResultUnsupported;
    }
    return kJoyResultOk;
}

void VirtualPadEnable(bool enable) {
    sVirtualEnabled = enable;
}

bool JoystickIsVirtual(int32 index) {
    return index >= 0 && index < sDeviceCount && sDevices[index].mVirtual;
}

void VirtualPadSetAxis(GamepadAxis axis, float value) {
    const float low    = axis >= kPadAxisLeftTrigger ? 0.0f : -1.0f;
    sVirtualAxis[axis] = std::clamp(value, low, 1.0f);
}

void VirtualPadSetButton(GamepadButton button, bool down) {
    sVirtualButtons[button] = down;
}

} // namespace platform
