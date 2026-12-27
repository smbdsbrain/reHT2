#ifdef __ANDROID__
#include "ui/MobileControlsWindow.h"

#include "core/GameApp.h"
#include "core/Settings.h"
#include "game/core/TheGame.h"
#include "game/tasks/viewer/Viewer.h"
#include "input/ControlsSettings.h"
#include "input/TouchControls.h"
#include "platform/TitanKeyboard.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_impl_sdl3.h"
#include "ui/menu/MainMenu.h"
#include "ui/menu/MenuControls.h"
#include "ui/menu/ingame/MenuInGameCtrl.h"
#include "ui/menu/ingame/MenuInGamePause.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace mobile {
namespace {
using Steer = ControlsSettings::Steer;

enum class Action { None, Save, Cancel, Original, Resume, Open };
struct Editor {
    ControlsSettings draft;
    bool open = false, inPause = false, buttons = false, failed = false;
    Action action = Action::None;
};
Editor editor;

constexpr ImU32 white = IM_COL32(242, 245, 249, 255);
constexpr ImU32 hint = IM_COL32(181, 198, 211, 255);
constexpr ImU32 amber = IM_COL32(255, 190, 75, 255);
constexpr ImU32 ink = IM_COL32(16, 25, 34, 255);

// Одинаковые границы для отрисовки и приёма касания, включая квадратный экран.
struct Panel {
    ImDrawList* draw;
    ImFont* font;
    ImVec2 origin;
    float u;

    ImVec2 pos(float x, float y) const { return {origin.x + x * u, origin.y + y * u}; }

    void text(float x, float y, const char* label, ImU32 color = white, float size = 3.4f, float width = 0) {
        const float h = size * u;
        ImVec2 at = pos(x, y);
        if (width > 0) at.x += (width * u - font->CalcTextSizeA(h, 100000, 0, label).x) * 0.5f;
        at.y -= h * 0.5f;
        draw->AddText(font, h, at, color, label);
    }

    bool button(float x, float y, float w, const char* label, bool active = false, bool filled = false) {
        const ImVec2 a = pos(x, y), b = pos(x + w, y + 11);
        ImGui::SetCursorScreenPos(a);
        const bool click = ImGui::InvisibleButton(label, ImVec2(w * u, 11 * u));
        const bool down = ImGui::IsItemActive();
        const ImU32 bg = filled ? amber : down ? IM_COL32(80, 84, 83, 255) :
            active ? IM_COL32(75, 60, 36, 255) : IM_COL32(44, 58, 72, 254);
        draw->AddRectFilled(a, b, bg, 2 * u);
        if (active) draw->AddRect(a, b, amber, 2 * u, 0, 0.22f * u);
        text(x, y + 5.45f, label, filled ? ink : active ? amber : white, 3.55f, w);
        return click;
    }

    void slider(float y, const char* label, int& value, int lo, int hi, const char* suffix = "%") {
        text(6, y, label);
        const float x = 56, w = 72;
        ImGui::SetCursorScreenPos(pos(x - 3, y - 5.5f));
        ImGui::InvisibleButton(label, ImVec2((w + 6) * u, 11 * u));
        if (ImGui::IsItemActive() || ImGui::IsItemClicked()) {
            const float ratio = (ImGui::GetIO().MousePos.x - pos(x, y).x) / (w * u);
            value = lo + int(std::lround(std::clamp(ratio, 0.0f, 1.0f) * (hi - lo)));
        }
        const float t = float(value - lo) / (hi - lo);
        draw->AddRectFilled(pos(x, y - 0.55f), pos(x + w, y + 0.55f), IM_COL32(65, 82, 95, 255), u);
        draw->AddRectFilled(pos(x, y - 0.55f), pos(x + w * t, y + 0.55f), amber, u);
        draw->AddCircleFilled(pos(x + w * t, y), 2.45f * u, amber);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d%s", value, suffix);
        text(133, y, buf, amber, 3.4f);
    }

    void driving(ControlsSettings& s) {
        text(6, 21, "Рулевое управление", hint);
        if (button(6, 25, 32, "Руль", s.touch && s.steer == Steer::Touch)) {
            s.touch = true; s.steer = Steer::Touch;
        }
        if (button(40, 25, 32, "Стрелки", s.touch && s.steer == Steer::Arrows)) {
            s.touch = true; s.steer = Steer::Arrows;
        }
        if (button(74, 25, 32, "Гироскоп", s.touch && (s.steer == Steer::Gyro || s.steer == Steer::Tilt))) {
            s.touch = true; s.steer = Steer::Gyro;
        }
        if (button(108, 25, 34, "Без кнопок", !s.touch)) s.touch = false;
        const bool tilt = s.touch && (s.steer == Steer::Gyro || s.steer == Steer::Tilt);
        const char* info = !s.touch ? "За рулём используйте клавиатуру или геймпад. Меню реагирует на касания." :
            tilt ? "Поворачивайте телефон как руль. Коснитесь центра руля для калибровки." :
            s.steer == Steer::Arrows ? "Удерживайте стрелку для поворота. Отпустите, чтобы выровнять колёса." :
            "Ведите пальцем влево и вправо. Отпустите, чтобы выровнять колёса.";
        text(6, 41, info, white, 3.05f);
        if (tilt) {
            slider(50, "Угол полного поворота", s.turnAngle, 15, 60, "°");
            text(6, 55, "Без гироскопа работает наклон. Если датчиков нет, ведите пальцем по рулю.", hint, 2.8f);
        }
        else if (s.touch) text(6, 51, "Чем выше касание педали, тем сильнее нажатие. Между педалями можно скользить.", hint, 2.95f);
        text(6, 64.5f, "Раскладка клавиатуры", hint);
        if (button(70, 59, 35, "Обычная", !s.titan)) s.titan = false;
        if (button(107, 59, 35, "Titan 2", s.titan)) s.titan = true;
    }

    void overlay(ControlsSettings& s) {
        slider(24, "Размер кнопок", s.size, 80, 120);
        slider(37, "Непрозрачность", s.opacity, 20, 90);
        text(6, 49, "Педали", hint);
        if (button(40, 43.5f, 32, "Слева", s.leftHanded)) s.leftHanded = true;
        if (button(74, 43.5f, 32, "Справа", !s.leftHanded)) s.leftHanded = false;
        text(6, 64, "На экране", hint);
        if (button(40, 58.5f, 32, "Передачи", s.gears)) s.gears = !s.gears;
        if (button(74, 58.5f, 32, "Сигнал", s.horn)) s.horn = !s.horn;
        if (button(108, 58.5f, 34, "Ручник", s.handbrake)) s.handbrake = !s.handbrake;
    }

    void show() {
        draw->AddRectFilled(origin, pos(148, 94), ink, 4 * u);
        draw->AddRect(origin, pos(148, 94), IM_COL32(91, 111, 130, 212), 4 * u, 0, 0.16f * u);
        text(6, 9.5f, "Управление", white, 5.3f);
        if (button(70, 4, 35, "Вождение", !editor.buttons)) editor.buttons = false;
        if (button(107, 4, 35, "Кнопки", editor.buttons)) editor.buttons = true;
        if (editor.buttons) overlay(editor.draft);
        else driving(editor.draft);
        if (editor.failed) text(6, 74, "Не удалось записать настройки профиля", amber, 3);
        draw->AddLine(pos(6, 77), pos(142, 77), IM_COL32(60, 80, 98, 255), 0.15f * u);
        if (button(6, 80, 41, editor.inPause ? "Коробка передач" : "Назначения клавиш")) editor.action = Action::Original;
        if (button(76, 80, 30, "Отмена")) editor.action = Action::Cancel;
        if (button(108, 80, 34, "Применить", false, true)) editor.action = Action::Save;
    }
};
} // namespace

void OpenControls(bool inPause) {
    editor = {};
    editor.draft = gControlsSettings;
    editor.inPause = inPause;
    editor.open = true;
}

bool ControlsOpen() { return editor.open; }

static bool InPause() {
    return gTheGame && gTheGame->mMenuInGamePause && gGameApp.mInputScreen == gTheGame->mMenuInGamePause;
}

void DrawPauseButtons(ImFont* font) {
    if (!InPause()) return;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float u = std::min(size.x / 154, size.y / 100);
    const ImVec2 origin {size.x / 2 - 36 * u, 7 * u};
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize({72 * u, 13 * u});
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##MobilePause", nullptr, flags)) {
        Panel panel {ImGui::GetWindowDrawList(), font, origin, u};
        if (panel.button(1, 1, 34, "Продолжить", false, true)) editor.action = Action::Resume;
        if (panel.button(37, 1, 34, "Управление")) editor.action = Action::Open;
    }
    ImGui::End();
}

bool HandleControlsEvent(const void* event) {
    if (!editor.open) return false;
    const auto& e = *static_cast<const SDL_Event*>(event);
    if (e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_ESCAPE || e.key.scancode == SDL_SCANCODE_AC_BACK)) {
        editor.action = Action::Cancel;
    }
    ImGui_ImplSDL3_ProcessEvent(&e);
    return e.type == SDL_EVENT_MOUSE_MOTION || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
           e.type == SDL_EVENT_MOUSE_BUTTON_UP || e.type == SDL_EVENT_MOUSE_WHEEL ||
           e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_TEXT_INPUT;
}

void DrawControls(ImFont* font) {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float u = std::min(size.x / 154, size.y / 100);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##MobileControls", nullptr, flags)) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled({0, 0}, size, IM_COL32(3, 10, 17, 179));
        Panel panel {draw, font, {(size.x - 148 * u) / 2, (size.y - 94 * u) / 2}, u};
        panel.show();
    }
    ImGui::End();
}

// Смена устройства и переходы между экранами происходят вне отрисовки.
void ApplyControls() {
    const auto action = editor.action;
    editor.action = Action::None;
    if (action == Action::None) return;
    if (!editor.open) {
        if (InPause()) {
            if (action == Action::Resume) gTheGame->PauseMenuCommand(MenuInGamePause::kBtnEscape);
            if (action == Action::Open) OpenControls(true);
        }
        return;
    }
    if (action == Action::Save) {
        const auto previous = gControlsSettings;
        gControlsSettings = editor.draft;
        if (!SaveSettings()) {
            gControlsSettings = previous;
            editor.failed = true;
            return;
        }
        gTouchControls.ApplySettings();
        platform::ApplyTitanKeyboard();
        gMenuControls->ApplyMobileInput();
        if (gViewerInstance) gViewerInstance->ApplyCabInputFlags();
    } else if (action == Action::Original) {
        if (editor.inPause) {
            gTheGame->mMenuInGamePause->SetActive();
            gMenuInGameCtrl->Open(gTheGame);
        } else {
            gMenuMain->SetActiveMenu(gMenuControls);
        }
    }
    editor.open = false;
}
} // namespace mobile
#endif
