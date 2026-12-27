#pragma once

#include "input/InputCodes.h"
#include "platform/Joystick.h"

#include <algorithm>
#include <cmath>

namespace mobile {

// Между экранами не переносим зажатые кнопки. В частности, A при
// продолжении игры не включает ручник, а B после паузы не даёт сигнал.
enum class PadMode { Off, Menu, Drive, Bind };
enum class Arrow { None, Up, Down, Left, Right };
enum class Layer { Base, View, Menu };

// Именованный SDL Gamepad не использует mButtons. В профиле водителя
// первые 24 кнопки джойстика представляют два ряда сочетаний.
constexpr int kKeys[] = {
    platform::kPadButtonSouth, platform::kPadButtonEast, platform::kPadButtonWest, platform::kPadButtonNorth,
    platform::kPadButtonLeftShoulder, platform::kPadButtonRightShoulder,
    platform::kPadButtonLeftStick, platform::kPadButtonRightStick,
    platform::kPadButtonDpadUp, platform::kPadButtonDpadDown, platform::kPadButtonDpadLeft, platform::kPadButtonDpadRight
};
constexpr int kKeysPerLayer = sizeof(kKeys) / sizeof(*kKeys);
static_assert(2 * kKeysPerLayer <= platform::kJoyButtonCount);

constexpr int PadCode(Layer layer, int index) {
    return layer == Layer::Base ? input::PadButtonCode(kKeys[index]) :
        input::kCodeJoyButtonFirst + (layer == Layer::Menu ? kKeysPerLayer : 0) + index;
}

inline void PressCode(platform::JoystickState& state, int code) {
    if (code >= input::kCodeJoyButtonFirst && code < input::kCodeJoyPovFirst)
        state.mButtons[code - input::kCodeJoyButtonFirst] = platform::JoystickState::kButtonDown;
    if (code >= input::kCodePadFirst && code < input::kCodePadTriggerFirst)
        state.mPadButtons[code - input::kCodePadFirst] = platform::JoystickState::kButtonDown;
}

struct GuardedKeys {
    int sell = input::PadButtonCode(platform::kPadButtonLeftStick);
    int save = PadCode(Layer::View, 6), load = PadCode(Layer::View, 7);
    bool needsHold(int code) const { return code == sell || code == save || code == load; }
};

struct PadActions {
    bool back = false, enter = false, click = false, release = false;
    float dx = 0, dy = 0; // доли высоты экрана в секунду
    int tab = 0;
    Arrow arrow = Arrow::None;
    Layer legend = Layer::Base;
    bool highBeam = false, photo = false, pause = false, mirror = false;
    int holdingCode = -1;
    float progress = 0;
};

class PadInput {
    PadMode mode = PadMode::Off;
    uint32 previous = 0, blocked = 0;
    bool click = false, waitForGas = false, waitForBrake = false;
    struct Press {
        int code = -1;
        uint64 start = 0;
        bool fired = false;
    };
    Press presses[kKeysPerLayer];
    bool viewUsed = false, menuUsed = false;
    uint64 layerStart = 0;
    Arrow repeated = Arrow::None;
    uint64 repeatAt = 0;

    static float speed(int axis) {
        const float raw = axis * .001f;
        const float t = std::clamp((std::abs(raw) - .18f) / .82f, 0.f, 1.f);
        return std::copysign(t * (.24f + 1.15f * t), raw);
    }

public:
    static constexpr uint32 bit(int button) { return uint32(1) << button; }
    static_assert(platform::kPadButtonCount <= 32);

    // Устройство выдаёт снимок со шкалой 1000. taps сохраняет короткие
    // нажатия, полностью прошедшие между двумя опросами.
    PadActions route(platform::JoystickState& state, PadMode next, uint64 now, uint32 taps = 0, GuardedKeys guard = {}) {
        using namespace platform;
        PadActions out;
        uint32 buttons = taps;
        for (int i = 0; i < kPadButtonCount; ++i)
            if (state.mPadButtons[i]) buttons |= bit(i);
        if (next != mode || next == PadMode::Off) {
            blocked = buttons;
            for (auto& key : presses) key = {};
            previous = 0;
            viewUsed = menuUsed = false;
            repeated = Arrow::None;
            waitForGas = waitForBrake = true;
            mode = next;
        }
        blocked &= buttons;
        buttons &= ~blocked;
        const uint32 edges = buttons & ~previous;
        const uint32 released = previous & ~buttons;
        previous = buttons;
        auto down = [&](int b) { return (buttons & bit(b)) != 0; };
        auto pressed = [&](int b) { return (edges & bit(b)) != 0; };
        const bool held = mode == PadMode::Menu && down(kPadButtonWest);
        out.click = held && !click;
        out.release = !held && click;
        click = held;
        if (mode == PadMode::Menu) {
            out.dx = speed(state.mPadAxis[kPadAxisLeftX]);
            out.dy = speed(state.mPadAxis[kPadAxisLeftY]);
            out.back = pressed(kPadButtonEast) || pressed(kPadButtonStart);
            out.enter = pressed(kPadButtonSouth);
            out.tab = pressed(kPadButtonRightShoulder) - pressed(kPadButtonLeftShoulder);
            // Диагональ крестовины не должна перескакивать сразу два пункта.
            const Arrow direction = down(kPadButtonDpadUp) ? Arrow::Up : down(kPadButtonDpadDown) ? Arrow::Down :
                                    down(kPadButtonDpadLeft) ? Arrow::Left : down(kPadButtonDpadRight) ? Arrow::Right : Arrow::None;
            if (direction != Arrow::None && (direction != repeated || now >= repeatAt)) {
                out.arrow = direction;
                repeatAt = now + (direction == repeated ? 125 : 390);
            }
            repeated = direction;
        }
        if (mode == PadMode::Menu || mode == PadMode::Off) {
            state = {};
            return out;
        }
        auto neutral = [](int32& value, bool& wait) {
            if (value <= 30) wait = false;
            if (wait) value = 0;
        };
        neutral(state.mPadAxis[kPadAxisRightTrigger], waitForGas);
        neutral(state.mPadAxis[kPadAxisLeftTrigger], waitForBrake);
        for (int i = 0; i < kPadButtonCount; ++i)
            state.mPadButtons[i] = down(i) ? JoystickState::kButtonDown : 0;
        if (mode == PadMode::Bind) return out;

        const bool view = down(kPadButtonBack), menu = down(kPadButtonStart);
        const Layer layer = view ? Layer::View : menu ? Layer::Menu : Layer::Base;
        if (pressed(kPadButtonBack)) viewUsed = false;
        if (pressed(kPadButtonStart)) menuUsed = false;
        if (pressed(kPadButtonBack) || pressed(kPadButtonStart)) layerStart = now;
        if (view && menu) viewUsed = menuUsed = true;
        if (layer != Layer::Base && now - layerStart >= 350) {
            out.legend = layer;
            if (view) viewUsed = true;
            if (menu) menuUsed = true;
        }
        state.mPadButtons[kPadButtonBack] = state.mPadButtons[kPadButtonStart] = 0;
        if ((released & bit(kPadButtonBack)) && !viewUsed) PressCode(state, input::PadButtonCode(kPadButtonBack));
        out.back = (released & bit(kPadButtonStart)) && !menuUsed;

        for (int i = 0; i < kKeysPerLayer; ++i) {
            const int button = kKeys[i];
            state.mPadButtons[button] = 0;
            Press& key = presses[i];
            // Сочетание выбирается по фронту второй кнопки. Если сначала
            // отпустить View, удерживаемая A не превратится в ручник.
            if (pressed(button)) {
                viewUsed |= view;
                menuUsed |= menu;
                key = {PadCode(layer, i), now, false};
            }
            if (!down(button)) {
                if (key.code == input::PadButtonCode(kPadButtonLeftStick) && key.code == guard.sell && !key.fired)
                    out.mirror = true; // прежнее короткое L3
                key = {};
                continue;
            }
            if (guard.needsHold(key.code)) {
                if (key.fired) continue;
                if (key.code < input::kCodeJoyPovFirst && key.code != PadCode(layer, i)) {
                    // Досрочное отпускание любой части сочетания отменяет его.
                    key.fired = true;
                    continue;
                }
                if (now - key.start < 1000) {
                    if (now - key.start >= 200) {
                        out.holdingCode = key.code;
                        out.progress = (now - key.start) * .001f;
                    }
                    continue;
                }
                key.fired = true;
            }
            if (key.code == PadCode(Layer::View, 8)) out.highBeam = pressed(button);
            else if (key.code == PadCode(Layer::View, 9)) out.pause = pressed(button);
            else if (key.code == PadCode(Layer::View, 10)) out.photo = pressed(button);
            else if (key.code == PadCode(Layer::Menu, 11)) PressCode(state, input::PadButtonCode(kPadButtonBack));
            else PressCode(state, key.code);
        }
        return out;
    }
};

} // namespace mobile
