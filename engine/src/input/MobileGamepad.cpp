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
#include "input/MobileBindings.h"
#include "input/TouchControls.h"
#include "platform/TitanKeyboard.h"
#include "platform/Window.h"
#include "third_party/imgui/imgui.h"
#include "ui/MobileControlsWindow.h"
#include "ui/menu/MainMenu.h"
#include "ui/menu/MenuControls.h"
#include "ui/menu/ingame/InGameMenu.h"
#include "ui/menu/ingame/MenuInGamePause.h"
#include "ui/menu/ingame/MenuInGameMy.h"
#include "ui/menu/ingame/MenuInGameRadio.h"
#include "ui/menu/ingame/MenuInGameRadioSearch.h"

#include <SDL3/SDL.h>
#include <cstdio>

namespace mobile {
namespace {
PadInput inputPad;
platform::JoystickState sample {};
uint32 device = 0, taps = 0;
bool focused = true, visible = false, dragging = false;
float px = -1, py = -1;
uint64 lastUpdate = 0;
Layer legend = Layer::Base;
const char* holding = nullptr;
float progress = 0;
constexpr struct { int action; const char* text; } kPanels[] = {
    {kActionHelp, "F1  Помощь"}, {kActionScore, "F2  Рейтинг"}, {kActionState, "F3  Статус"},
    {kActionMyCompany, "F4  Фирма"}, {kActionRadio, "F5  Рация"}, {-1, "Закрыть"}
};
int selected = -1, pending = -1;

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

bool PanelOpen() {
    return gTheGame && gGameApp.mInputScreen == gTheGame && gPauseScreenshot &&
           gMenuControls && gMenuControls->IsAnyHudPanelOpen();
}

MenuInGameRadio* RadioDialog() {
    for (auto* dialog : {gMenuInGameRadioPolice, gMenuInGameRadioMafia, gMenuInGameRadioOpponent, gMenuInGameRadioNeighbor})
        if (dialog && gGameApp.mInputScreen == dialog) return dialog;
    return nullptr;
}

const char* MenuHint() {
    if (!GamepadActive() || !gTheGame || !gGameApp.mInputScreen || ControlsOpen() || IsGameLoading()) return nullptr;
    if (gGameApp.mGamePause) return "A   продолжить       B   в рейс";
    if (gGameApp.mInputScreen == gMenuInGameMy) return gMenuInGameMy->GamepadHint();
    if (gGameApp.mInputScreen == gMenuInGameRadioSearch)
        return gMenuInGameRadioSearch->HasCandidates() ? "Крестовина   абонент      A   вызвать      B   назад" :
            "В эфире никого нет      B   в рейс";
    if (RadioDialog()) return "Крестовина   выбор      A   подтвердить      B   назад";
    return nullptr;
}

bool NavigateMenu(const PadActions& actions) {
    if (!gTheGame || ControlsOpen()) return false;
    const int dx = (actions.arrow == Arrow::Right) - (actions.arrow == Arrow::Left);
    const int dy = (actions.arrow == Arrow::Down) - (actions.arrow == Arrow::Up);
    if (auto* dialog = RadioDialog()) {
        dialog->GamepadSelect(dx + dy, actions.enter, actions.back);
        return true;
    }
    if (!dx && !dy && !actions.enter && !actions.back) return false;
    if (gGameApp.mInputScreen == gMenuInGameMy)
        return gMenuInGameMy->GamepadSelect(dx, dy, actions.enter, actions.back);
    if (gGameApp.mInputScreen == gMenuInGameRadioSearch && !actions.back) {
        gMenuInGameRadioSearch->GamepadSelect(dx + dy, actions.enter);
        return true;
    }
    return false;
}

bool Driving() {
    return gTheGame && gViewerInstance && gGameApp.mInputScreen == gTheGame && !gGameApp.mGamePause && !PanelOpen();
}

void ResetPad() {
    if (dragging) Click(false);
    if (platform::IsMobileGamepad(gCurrentJoyIndex)) platform::JoystickRumble(0, 0, 0);
    taps = 0;
    visible = false;
    selected = pending = -1;
    legend = Layer::Base;
    holding = nullptr;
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
    const uint32 id = (gControlsSettings.gamepad || !platform::HasTouchScreen()) ? platform::MobileGamepadId() : 0;
    if (device != id) {
        ResetPad();
        device = id;
    }
    if (!gMenuControls || IsGameLoading()) return;
    // Не переоткрывать профиль при редактировании привязок или смене водителя.
    const bool main = gMenuMain && gGameApp.mInputScreen == gMenuMain && !gMenuMain->m_pCurrentActiveMenu;
    const bool pause = gTheGame && gTheGame->mMenuInGamePause && gGameApp.mInputScreen == gTheGame->mMenuInGamePause;
    const bool active = platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex);
    if ((main || Driving() || PanelOpen() || pause || gGameApp.mGamePause || ControlsOpen()) && (active != (device != 0))) {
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
    auto code = [](int action) { return gMenuControls->GetAltBinding(action); };
    GuardedKeys guard;
    if (gMenuControls) guard = {code(kActionSell), code(kActionQuickSave), code(kActionQuickLoad)};
    const PadActions actions = inputPad.route(state, mode, now, taps, guard);
    legend = actions.legend;
    holding = nullptr;
    if (actions.holdingCode != -1) {
        holding = actions.holdingCode == guard.sell ? "Сброс груза" :
                  actions.holdingCode == guard.save ? "Быстрое сохранение" : "Быстрая загрузка";
        progress = actions.progress;
    }
    taps = 0;
    if (actions.release) Click(false);
    if (mode == PadMode::Menu && gGameApp.mGamePause) {
        if (actions.enter || actions.back) Key(SDL_SCANCODE_PAUSE, SDLK_PAUSE);
        return;
    }
    if (mode == PadMode::Menu && PanelOpen()) {
        visible = false;
        const int current = gMenuControls->IsHudControlsPanelOpen() ? 0 : gMenuControls->IsHudRatingPanelOpen() ? 1 : 2;
        if (selected < 0) selected = current;
        const int count = int(std::size(kPanels));
        if (actions.arrow == Arrow::Up || actions.arrow == Arrow::Left) selected = (selected + count - 1) % count;
        if (actions.arrow == Arrow::Down || actions.arrow == Arrow::Right) selected = (selected + 1) % count;
        if (actions.back || actions.enter) {
            pending = actions.enter && selected != current ? kPanels[selected].action : -1;
            Key(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE);
        }
        return;
    }
    selected = -1;
    if (mode == PadMode::Drive && gMenuControls) {
        if (pending >= 0) PressCode(state, code(pending));
        if (actions.mirror) PressCode(state, code(kActionTv));
        if (actions.highBeam) {
            PressCode(state, code(kActionAccel2));
            PressCode(state, code(kActionBeams));
        }
        if (actions.photo) Key(SDL_SCANCODE_F6, SDLK_F6);
        if (actions.pause) Key(SDL_SCANCODE_PAUSE, SDLK_PAUSE);
        gTouchControls.MergeButtons(state);
    }
    pending = -1;
    if (mode == PadMode::Menu) {
        MoveCursor(actions, dt);
        if (actions.arrow != Arrow::None) visible = false;
        if (NavigateMenu(actions)) return;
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
    if (actions.tab && ControlsOpen()) StepGamepadPage(actions.tab);
}

const platform::JoystickState& GamepadSample() {
    return sample;
}

bool GamepadActive() {
    return device && focused && platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex);
}

bool GamepadCursorVisible() {
    return visible;
}

bool GamepadOverlayVisible() {
    return visible || selected >= 0 || legend != Layer::Base || holding || MenuHint();
}

void DrawGamepadOverlay(ImFont* font) {
    ImDrawList* draw = ImGui::GetForegroundDrawList();
    const auto size = ImGui::GetIO().DisplaySize;
    const float u = std::min(size.y / 600.f, size.x / 780.f);
    const auto green = IM_COL32(145, 247, 145, 255), amber = IM_COL32(255, 242, 129, 255);
    auto pos = [&](float x, float y) { return ImVec2(size.x/2 + x*u, size.y + y*u); };
    auto plate = [&](float w, float h) {
        draw->AddRectFilled(pos(-w, -h), pos(w, -17), IM_COL32(4, 17, 7, 231), 7*u);
        draw->AddRect(pos(-w, -h), pos(w, -17), IM_COL32(113, 179, 107, 235), 7*u, 0, u);
    };
    auto label = [&](float x, float y, const char* text, float width, ImU32 color) {
        const float span = font->CalcTextSizeA(1, 100000, 0, text).x;
        const float height = std::min(20.f, width/span);
        draw->AddText(font, height*u, pos(x - span*height/2, y - height/2), color, text);
    };
    if (const char* hint = MenuHint()) {
        plate(315, 55);
        label(0, -36, hint, 590, green);
    }
    if (selected >= 0 && PanelOpen()) {
        plate(362, 84);
        for (int i = 0; i < int(std::size(kPanels)); ++i) {
            const float x = (i - 2.5f)*118;
            if (i == selected) draw->AddRectFilled(pos(x-57,-79), pos(x+57,-49), IM_COL32(56,99,44,255), 3*u);
            label(x, -64, kPanels[i].text, 108, i == selected ? amber : green);
        }
        label(0, -34, "Крестовина   выбор       A   открыть / закрыть       B   в рейс", 647, green);
    }
    if (legend != Layer::Base && Driving()) {
        plate(240, 244);
        label(0, -223, legend == Layer::View ? "УДЕРЖИВАЙТЕ VIEW" : "УДЕРЖИВАЙТЕ MENU", 400, amber);
        for (int i = 0; i < kKeysPerLayer; ++i) {
            const int code = PadCode(legend, i);
            const char* name = nullptr;
            char caption[80];
            for (auto& b : kBindings) {
                if (gMenuControls->GetAltBinding(b.action) != code) continue;
                std::snprintf(caption, sizeof(caption), "%s%s", b.label, NeedsHold(b.action) ? "  1 с" : "");
                name = caption;
            }
            if (code == PadCode(Layer::View, 8)) name = "Дальний свет";
            if (code == PadCode(Layer::View, 9)) name = "Пауза";
            if (code == PadCode(Layer::View, 10)) name = "Снимок F6";
            if (code == PadCode(Layer::Menu, 11)) name = "Карта";
            const float x = i < 6 ? -116 : 116, y = -192 + (i % 6)*31;
            label(x-74, y, ButtonName(PadCode(Layer::Base, i)), 69, amber);
            label(x+35, y, name ? name : "-", 142, green);
        }
    }
    if (holding && Driving()) {
        const float y = legend == Layer::Base ? -83.f : -281.f;
        draw->AddRectFilled(pos(-114, y-18), pos(114, y+28), IM_COL32(4,17,7,231), 6*u);
        label(0, y, holding, 210, amber);
        draw->AddLine(pos(-99, y+17), pos(99, y+17), IM_COL32(56,99,44,255), 4*u);
        draw->AddLine(pos(-99, y+17), pos(-99 + progress*198, y+17), amber, 4*u);
    }
    if (!visible) return;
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
