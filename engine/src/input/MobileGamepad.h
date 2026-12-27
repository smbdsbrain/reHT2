#pragma once

#ifdef __ANDROID__
#include "platform/Joystick.h"

namespace mobile {
void GamepadEvent(const void* event);
void PrepareGamepad();
void RouteGamepad(platform::JoystickState& state);
const platform::JoystickState& GamepadSample();
bool GamepadCursorVisible();
void DrawGamepadCursor();
}
#endif
