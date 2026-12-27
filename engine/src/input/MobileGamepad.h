#pragma once

#ifdef __ANDROID__
#include "platform/Joystick.h"
struct ImFont;

namespace mobile {
void GamepadEvent(const void* event);
void PrepareGamepad();
void RouteGamepad(platform::JoystickState& state);
const platform::JoystickState& GamepadSample();
bool GamepadActive();
bool GamepadCursorVisible();
bool GamepadOverlayVisible();
void DrawGamepadOverlay(ImFont* font);
}
#endif
