#pragma once

#include "platform/Joystick.h"

#include <algorithm>
#include <cmath>

namespace mobile {

// Между экранами не переносим зажатые кнопки. В частности, A при
// продолжении игры не включает ручник, а B после паузы не даёт сигнал.
enum class PadMode { Off, Menu, Drive, Bind };
enum class Arrow { None, Up, Down, Left, Right };

struct PadActions {
    bool back = false, enter = false, click = false, release = false;
    float dx = 0, dy = 0; // доли высоты экрана в секунду
    int tab = 0;
    Arrow arrow = Arrow::None;
};

class PadInput {
    PadMode mode = PadMode::Off;
    uint32 previous = 0, blocked = 0;
    bool click = false, waitForGas = false, waitForBrake = false;
    bool holding = false, dropped = false;
    uint64 holdStart = 0;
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
    PadActions route(platform::JoystickState& state, PadMode next, uint64 now, uint32 taps = 0) {
        using namespace platform;
        PadActions out;
        uint32 buttons = taps;
        for (int i = 0; i < kPadButtonCount; ++i)
            if (state.mPadButtons[i]) buttons |= bit(i);
        if (next != mode || next == PadMode::Off) {
            blocked = buttons;
            holding = dropped = false;
            repeated = Arrow::None;
            waitForGas = waitForBrake = true;
            mode = next;
        }
        blocked &= buttons;
        buttons &= ~blocked;
        const uint32 edges = buttons & ~previous;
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
        out.back = pressed(kPadButtonStart);
        // Start оставляем для паузы. Его старое действие (зеркало)
        // передаём коротким нажатием LS, сброс груза требует удержания.
        buttons &= ~(bit(kPadButtonStart) | bit(kPadButtonLeftStick));
        if (pressed(kPadButtonLeftStick)) {
            holding = true;
            dropped = false;
            holdStart = now;
        }
        if (holding && !(previous & bit(kPadButtonLeftStick))) {
            if (!dropped) buttons |= bit(kPadButtonStart);
            holding = false;
        } else if (holding && !dropped && now - holdStart >= 1000) {
            buttons |= bit(kPadButtonLeftStick);
            dropped = true;
        }
        for (int i = 0; i < kPadButtonCount; ++i)
            state.mPadButtons[i] = down(i) ? JoystickState::kButtonDown : 0;
        return out;
    }
};

} // namespace mobile
