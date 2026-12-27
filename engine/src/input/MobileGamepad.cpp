#ifdef __ANDROID__
#include "input/MobileGamepad.h"

#include "core/GameApp.h"
#include "core/LoadingState.h"
#include "game/core/TheGame.h"
#include "game/tasks/viewer/Viewer.h"
#include "input/ControlsSettings.h"
#include "input/InputDevices.h"
#include "input/InputManager.h"
#include "input/InputPoll.h"
#include "input/MobilePadInput.h"
#include "platform/Window.h"
#include "third_party/imgui/imgui.h"
#include "ui/MobileControlsWindow.h"
#include "ui/menu/MainMenu.h"
#include "ui/menu/MenuControls.h"
#include "ui/menu/ingame/MenuInGamePause.h"

#include <SDL3/SDL.h>

namespace mobile {
namespace {
PadInput inputPad;
platform::JoystickState sample {};
uint32 device = 0, taps = 0;
bool focused = true, visible = false, dragging = false;
float px = -1, py = -1;
uint64 lastUpdate = 0;

SDL_Window* Window() {
    return static_cast<SDL_Window*>(platform::MainWindowSdlWindow());
}

void Click(bool down) {
    dragging = down;
    if (!Window()) return;
    SDL_Event e {};
    e.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = SDL_GetWindowID(Window());
    e.button.button = SDL_BUTTON_LEFT;
    e.button.x = px;
    e.button.y = py;
    e.button.down = down;
    e.button.clicks = 1;
    SDL_PushEvent(&e);
}

void Key(SDL_Scancode code, SDL_Keycode key) {
    if (!Window()) return;
    for (bool down : {true, false}) {
        SDL_Event e {};
        e.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
        e.key.windowID = SDL_GetWindowID(Window());
        e.key.scancode = code;
        e.key.key = key;
        e.key.down = down;
        SDL_PushEvent(&e);
    }
}

void MoveCursor(const PadActions& actions, float dt) {
    if (!Window()) return;
    int w = 0, h = 0;
    if (!SDL_GetWindowSize(Window(), &w, &h) || w < 1 || h < 1) return;
    if (px < 0 || px >= w || py < 0 || py >= h) {
        px = w * .5f;
        py = h * .5f;
    }
    if (actions.dx || actions.dy || actions.click) {
        visible = true;
        px = std::clamp(px + actions.dx * dt * h, 0.f, float(w - 1));
        py = std::clamp(py + actions.dy * dt * h, 0.f, float(h - 1));
        SDL_Event e {};
        e.type = SDL_EVENT_MOUSE_MOTION;
        e.motion.windowID = SDL_GetWindowID(Window());
        e.motion.state = dragging ? SDL_BUTTON_LMASK : 0;
        e.motion.x = px;
        e.motion.y = py;
        SDL_PushEvent(&e);
    }
    if (actions.click) Click(true);
}

bool Driving() {
    return gTheGame && gViewerInstance && gGameApp.mInputScreen == gTheGame && !gGameApp.mGamePause;
}

void ResetPad() {
    if (dragging) Click(false);
    if (platform::IsMobileGamepad(gCurrentJoyIndex)) platform::JoystickRumble(0, 0, 0);
    taps = 0;
    visible = false;
    inputPad = {};
    sample = {};
    // Удалить и одноразовые команды прошлого устройства, не трогая клавиатуру.
    for (int i = 0; i < input::kDeviceKeyCount; ++i) {
        gPadButtonHeld[i] = 0;
        gPadButtonPressTime[i] = 0;
        gKeyEntries[input::DeviceKeyCode(i)].pressed = 0;
    }
    for (int i = 0; i < platform::kPadAxisCount; ++i) {
        auto& axis = gAxisEntries[input::kJoyAxisSlotCount + i];
        axis.value = i < platform::kPadAxisLeftTrigger ? 0.f : (axis.inverted ? 1.f : -1.f);
    }
}
} // namespace

void GamepadEvent(const void* event) {
    const SDL_Event& e = *static_cast<const SDL_Event*>(event);
    switch (e.type) {
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
            if (focused && e.gbutton.which == device && e.gbutton.button < platform::kPadButtonCount)
                taps |= PadInput::bit(e.gbutton.button);
            break;
        case SDL_EVENT_FINGER_DOWN:
            if (!dragging) visible = false;
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
            focused = false;
            if (device) ResetPad();
            break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
        case SDL_EVENT_DID_ENTER_FOREGROUND:
            focused = true;
            break;
    }
}

void PrepareGamepad() {
    platform::RefreshMobileGamepad();
    const uint32 id = gControlsSettings.gamepad ? platform::MobileGamepadId() : 0;
    if (device != id) {
        ResetPad();
        device = id;
    }
    if (!gMenuControls || IsGameLoading()) return;
    // Не переоткрывать профиль при редактировании привязок или смене водителя.
    const bool main = gMenuMain && gGameApp.mInputScreen == gMenuMain && !gMenuMain->m_pCurrentActiveMenu;
    const bool pause = gTheGame && gTheGame->mMenuInGamePause && gGameApp.mInputScreen == gTheGame->mMenuInGamePause;
    const bool active = platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex);
    if ((main || Driving() || pause || ControlsOpen()) && (active != (device != 0))) {
        gMenuControls->ApplyMobileInput();
        if (gViewerInstance) gViewerInstance->ApplyCabInputFlags();
    }
    if (gJoyDeviceCaps && platform::IsMobileGamepad(gCurrentJoyIndex)) {
        const bool enabled = device && focused && gControlsSettings.padRumble &&
                             platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex) && platform::MobileGamepadHasRumble();
        if (!enabled && gJoyDeviceCaps->mHasRumble) platform::JoystickRumble(0, 0, 0);
        gJoyDeviceCaps->mHasRumble = enabled;
    }
}

void RouteGamepad(platform::JoystickState& state) {
    using namespace platform;
    if (!IsMobileGamepad(gCurrentInputDevice.mJoyIndex)) {
        // При выборе клавиатуры индекс последнего джойстика остаётся в SDL.
        if (IsMobileGamepad(gCurrentJoyIndex)) state = {};
        taps = 0;
        if (dragging) Click(false);
        visible = false;
        return;
    }
    PadMode mode = PadMode::Off;
    if (device && focused && !IsGameLoading() && gGameApp.mInputScreen) {
        mode = Driving() ? PadMode::Drive : PadMode::Menu;
        if (gMenuControls && gGameApp.mInputScreen == gMenuControls && gMenuControls->IsBindingKey())
            mode = PadMode::Bind;
    }
    sample = state;
    const uint64 now = SDL_GetTicks();
    const float dt = std::min(now - lastUpdate, uint64(50)) * .001f;
    lastUpdate = now;
    const PadActions actions = inputPad.route(state, mode, now, taps);
    taps = 0;
    if (actions.release) Click(false);
    if (mode == PadMode::Menu) {
        MoveCursor(actions, dt);
        if (actions.arrow != Arrow::None) visible = false;
        switch (actions.arrow) {
            case Arrow::Up: Key(SDL_SCANCODE_UP, SDLK_UP); break;
            case Arrow::Down: Key(SDL_SCANCODE_DOWN, SDLK_DOWN); break;
            case Arrow::Left: Key(SDL_SCANCODE_LEFT, SDLK_LEFT); break;
            case Arrow::Right: Key(SDL_SCANCODE_RIGHT, SDLK_RIGHT); break;
            case Arrow::None: break;
        }
    } else {
        visible = false;
    }
    if (actions.back) Key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
    if (actions.enter) Key(SDL_SCANCODE_RETURN, SDLK_RETURN);
    if (actions.tab && ControlsOpen()) StepControlsTab(actions.tab);
}

const platform::JoystickState& GamepadSample() {
    return sample;
}

bool GamepadCursorVisible() {
    return visible;
}

void DrawGamepadCursor() {
    if (!visible) return;
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const float u = ImGui::GetIO().DisplaySize.y / 600.f;
    const ImVec2 p {px, py};
    const auto color = dragging ? IM_COL32(255, 246, 122, 255) : IM_COL32(153, 255, 143, 255);
    const float r = (dragging ? 7 : 10) * u;
    draw->AddCircle(p, r, IM_COL32(0, 8, 0, 228), 32, 4 * u);
    draw->AddCircle(p, r, color, 32, 1.8f * u);
    draw->AddCircleFilled(p, 3 * u, IM_COL32(0, 8, 0, 255));
    draw->AddCircleFilled(p, 2 * u, color);
}
} // namespace mobile
#endif
