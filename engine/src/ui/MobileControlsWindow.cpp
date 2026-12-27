#ifdef __ANDROID__
#include "ui/MobileControlsWindow.h"

#include "core/GameApp.h"
#include "core/Settings.h"
#include "game/core/TheGame.h"
#include "game/tasks/viewer/Viewer.h"
#include "graphics/DisplayState.h"
#include "input/ControlsSettings.h"
#include "input/GamepadLayout.h"
#include "input/MobileGamepad.h"
#include "input/MobileBindings.h"
#include "input/TouchControls.h"
#include "platform/TitanKeyboard.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_impl_sdl3.h"
#include "third_party/imgui/imgui_internal.h"
#include "ui/GraphicsSettingsWindow.h"
#include "ui/menu/MainMenu.h"
#include "ui/menu/MenuControls.h"
#include "ui/menu/ingame/MenuInGameCtrl.h"
#include "ui/menu/ingame/MenuInGamePause.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace mobile {
namespace {
using Steer = ControlsSettings::Steer;

enum class Action {
    None,
    Save,
    Cancel,
    Original,
    Resume,
    Open
};
struct Editor {
    ControlsSettings draft;
    bool open = false, inPause = false, scheme = false, failed = false, vibration = false;
    uint64 testedUntil = 0;
    bool testFailed = false;
    std::array<int, kActionCount> codes {};
    int page = 0, selected = -1;
    bool loaded = false, changed = false;
    int tab = 0;
    Action action = Action::None;
};
Editor editor;

bool PadProfile() {
    return gMenuControls && platform::IsMobileGamepad(gCurrentInputDevice.mJoyIndex);
}

constexpr int kPageSize = 8;
constexpr int kPages = int(std::size(kBindings)) / kPageSize;
static_assert(std::size(kBindings) % kPageSize == 0);

void FlipPage(int direction) {
    editor.page = (editor.page + kPages + direction) % kPages;
}

void StopTest() {
    if (editor.testedUntil) platform::TestMobileRumble(0, 0);
    editor.testedUntil = 0;
}

// Центр и размеры в координатах меню 800 × 600. Рамку и подсветку
// боковой кнопки в главном меню рисует само меню игры.
constexpr ImU32 kGreen    = IM_COL32(133, 239, 143, 255);
constexpr ImU32 kSelected = IM_COL32(255, 247, 142, 255);
constexpr ImU32 kWhite    = IM_COL32(230, 239, 213, 255);
constexpr ImU32 kDim      = IM_COL32(166, 199, 157, 255);
constexpr ImU32 kDark     = IM_COL32(5, 11, 8, 255);

enum class Icon {
    Wheel,
    Arrows,
    Gyro,
    Keyboard
};

struct Panel {
    ImDrawList* draw;
    ImFont* font;
    ImVec2 origin;
    float u;

    ImVec2 pos(float x, float y) const { return {origin.x + x * u, origin.y + y * u}; }

    void line(float x, float y, float x2, float y2, ImU32 color, float thickness = 1) {
        draw->AddLine(pos(x, y), pos(x2, y2), color, thickness * u);
    }

    // Градиент на вершинах скруглённого прямоугольника. Альфа сглаженных
    // краёв остаётся такой же, как при обычном AddRectFilled.
    void gradient(float x, float y, float w, float h, float radius, ImU32 top, ImU32 bottom) {
        const ImVec2 a  = pos(x - w / 2, y - h / 2);
        const ImVec2 b  = pos(x + w / 2, y + h / 2);
        const int first = draw->VtxBuffer.Size;
        draw->AddRectFilled(a, b, top, radius * u);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, first, draw->VtxBuffer.Size, a, {a.x, b.y}, top, bottom);
    }

    void rim(float x, float y, float w, float h, float radius, ImU32 color, float thickness = 1) {
        draw->AddRect(pos(x - w / 2, y - h / 2), pos(x + w / 2, y + h / 2), color, radius * u, 0, thickness * u);
    }

    void text(float x, float y, const char* label, ImU32 color, float size, float width) {
        const float span   = font->CalcTextSizeA(1, 100000, 0, label).x;
        const float height = std::min(size, width / span) * u;
        const auto center  = pos(x, y);
        const ImVec2 at {center.x - span * height / 2, center.y - height / 2};
        draw->AddText(font, height, {at.x + u, at.y + u}, IM_COL32(0, 0, 0, 245), label);
        draw->AddText(font, height, at, color, label);
    }

    bool hit(float x, float y, float w, float h, const char* label, bool navigate = true) {
        ImGui::SetCursorScreenPos(pos(x - w / 2, y - h / 2));
        const bool click = ImGui::InvisibleButton(label, {w * u, h * u}, navigate ? ImGuiButtonFlags_EnableNav : 0);
        if (navigate && ImGui::IsItemFocused() && ImGui::GetIO().NavVisible) {
            ImGui::GetForegroundDrawList()->AddRect(pos(x - w/2, y - h/2), pos(x + w/2, y + h/2),
                                                    kSelected, 5 * u, 0, 2 * u);
        }
        return click;
    }

    // Чёрная клавиша с зелёной окантовкой и бликом вдоль верхнего края.
    void key(float x, float y, float w, float h, float radius, bool lit, bool down) {
        const auto glow = lit || down ? IM_COL32(64, 248, 80, 65) : IM_COL32(87, 190, 86, 33);
        rim(x, y, w + 3, h + 3, radius + 1.5f, glow, 4);
        rim(x, y, w, h, radius, glow, 5);
        gradient(x, y, w, h, radius, lit ? IM_COL32(185, 241, 134, 255) : IM_COL32(133, 176, 116, 255), IM_COL32(43, 61, 43, 255));
        gradient(x, y, w - 2, h - 2, radius - 1, IM_COL32(0, 5, 1, 255), IM_COL32(53, 105, 54, 255));
        const auto top = down ? kDark : lit ? IM_COL32(54, 100, 44, 255)
                                            : IM_COL32(27, 44, 29, 255);
        gradient(x, y, w - 5, h - 5, radius - 2, top, kDark);
        if (lit)
            rim(x, y, w - 4, h - 4, radius - 2, IM_COL32(96, 238, 92, 175), 1.3f);
        if (!down)
            line(x - w / 2 + radius, y - h / 2 + 3, x + w / 2 - radius, y - h / 2 + 3, IM_COL32(195, 247, 172, 82));
    }

    bool button(float x, float y, float w, float h, const char* label, bool active = false) {
        const bool click = hit(x, y, w + 4, h + 6, label);
        const bool down  = ImGui::IsItemActive();
        key(x, y, w, h, h / 2, active, down);
        text(x, y + (down ? 1 : 0), label, active || down ? kSelected : kGreen, 23, w - h * .68f);
        return click;
    }

    void icon(float x, float y, Icon symbol, ImU32 c) {
        auto p       = [&](float dx, float dy) { return pos(x + dx, y + dy); };
        auto segment = [&](float a, float b, float e, float f) { draw->AddLine(p(a, b), p(e, f), c, 2.4f * u); };
        switch (symbol) {
            case Icon::Wheel:
                draw->AddCircle(p(0, 0), 14 * u, c, 32, 2.6f * u);
                draw->AddCircleFilled(p(0, 0), 3.6f * u, c);
                segment(-13, -3, 0, 0);
                segment(0, 0, 13, -3);
                segment(0, 0, 0, 13);
                break;
            case Icon::Arrows:
                for (int d : {-1, 1}) {
                    segment(d * 5, -10, d * 15, 0);
                    segment(d * 15, 0, d * 5, 10);
                    segment(d * 15, 0, d * 2, 0);
                }
                break;
            case Icon::Gyro:
                segment(-13, -3, 8, -11);
                segment(8, -11, 13, 3);
                segment(13, 3, -8, 11);
                segment(-8, 11, -13, -3);
                segment(6, -6, 8, 0);
                for (int d : {-1, 1}) {
                    const float start = d < 0 ? 3.14159f : 0;
                    draw->PathArcTo(p(0, 0), 18 * u, start - .4f, start + .78f, 10);
                    draw->PathStroke(c, 0, 1.8f * u);
                    draw->AddTriangleFilled(p(11 * d, 15 * d), p(12 * d, 8 * d), p(18 * d, 13 * d), c);
                }
                break;
            case Icon::Keyboard:
                draw->AddRect(p(-17, -10), p(17, 10), c, 2 * u, 0, 2 * u);
                for (int i = -2; i <= 2; ++i) {
                    for (int j : {-5, 0})
                        draw->AddRectFilled(p(i * 5 - 1.6f, j - 1.5f), p(i * 5 + 1.6f, j + 1.5f), c);
                }
                segment(-8, 5, 8, 5);
                break;
        }
    }

    bool mode(float x, const char* name, Icon symbol, bool active) {
        const bool click = hit(x, -83, 91, 83, name);
        const bool down  = ImGui::IsItemActive();
        key(x, -83, 86, 75, 7, active, down);
        const ImU32 color = active || down ? kSelected : kGreen;
        icon(x, -95 + int(down), symbol, color);
        text(x, -63 + int(down), name, color, 19.5f, 77);
        return click;
    }

    void selector(float y, const char* name, const char* a, const char* b, bool& right) {
        text(-120, y, name, kWhite, 21, 124);
        if (button(-1, y, 108, 38, a, !right))
            right = false;
        if (button(116, y, 108, 38, b, right))
            right = true;
    }

    void check(float x, const char* name, bool& value) {
        if (hit(x, 80, 116, 48, name))
            value = !value;
        const auto color = value ? kSelected : kDim;
        gradient(x - 43, 80, 18, 18, 2, kDark, IM_COL32(50, 66, 42, 255));
        rim(x - 43, 80, 18, 18, 2, value ? kSelected : kGreen, 1.4f);
        if (value) {
            line(x - 49, 78, x - 43, 84, kSelected, 2.5f);
            line(x - 43, 84, x - 32, 69, kSelected, 2.5f);
        }
        text(x + 12, 80, name, color, 20, 78);
    }

    void slider(float y, const char* label, int& value, int lo, int hi, const char* suffix = "%", int step = 1) {
        text(-117, y, label, kWhite, 20, 128);
        constexpr float start = -18, end = 92;
        ImGui::PushID(label);
        for (int d : {-1, 1}) {
            const float x = d < 0 ? start - 22 : end + 22;
            if (hit(x, y, 28, 46, d < 0 ? "minus" : "plus"))
                value = std::clamp(value + d*step, lo, hi);
            const auto c = ImGui::IsItemActive() ? kSelected : kGreen;
            draw->AddTriangle(pos(x + d * 5, y), pos(x - d * 4, y - 8), pos(x - d * 4, y + 8), c, 1.8f * u);
        }
        hit((start + end) / 2, y, end - start + 14, 46, "track", false);
        if (ImGui::IsItemActive() || ImGui::IsItemClicked()) {
            const float ratio = (ImGui::GetIO().MousePos.x - pos(start, y).x) / ((end - start) * u);
            value             = lo + int(std::lround(std::clamp(ratio, 0.0f, 1.0f) * (hi - lo)));
        }
        ImGui::PopID();
        const float k = start + (end - start) * (value - lo) / (hi - lo);
        for (int i = 0; i <= 10; ++i) {
            const float x = start + i * (end - start) / 10;
            line(x, y - 5, x, y - (i % 5 ? 8 : 11), IM_COL32(155, 193, 139, 165));
        }
        gradient((start + end) / 2, y, end - start + 6, 8, 2, IM_COL32(0, 0, 0, 255), IM_COL32(113, 141, 98, 255));
        line(start, y, end, y, kDark, 4);
        line(start, y, k, y, kGreen, 2);
        gradient(k, y, 13, 30, 3, IM_COL32(88, 174, 85, 255), kDark);
        rim(k, y, 13, 30, 3, kDark, 1.5f);
        line(k, y - 10, k, y + 6, kGreen, 4);
        line(k, y - 10, k, y - 4, kWhite, 2.5f);
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%d%s", value, suffix);
        text(153, y, buf, kSelected, 20, 47);
    }

    void driving(ControlsSettings& s) {
        const bool tilt = s.touch && (s.steer == Steer::Gyro || s.steer == Steer::Tilt);
        if (mode(-136.5f, "РУЛЬ", Icon::Wheel, s.touch && s.steer == Steer::Touch)) {
            s.touch = true;
            s.steer = Steer::Touch;
        }
        if (mode(-45.5f, "СТРЕЛКИ", Icon::Arrows, s.touch && s.steer == Steer::Arrows)) {
            s.touch = true;
            s.steer = Steer::Arrows;
        }
        if (mode(45.5f, "ГИРОСКОП", Icon::Gyro, tilt)) {
            s.touch = true;
            s.steer = Steer::Gyro;
        }
        if (mode(136.5f, "БЕЗ КНОПОК", Icon::Keyboard, !s.touch))
            s.touch = false;
        if (tilt) {
            text(0, -22, "Поворачивайте телефон. Касание руля задаёт ноль.", kWhite, 20, 349);
            slider(16, "УГОЛ ПОВОРОТА", s.turnAngle, 15, 60, "°");
        } else {
            const char* hint = !s.touch ? "Используйте клавиатуру или геймпад." : s.steer == Steer::Arrows ? "Для поворота удерживайте стрелку."
                                                                                                           : "Ведите пальцем по рулю влево и вправо.";
            text(0, -11, hint, kWhite, 21, 351);
            text(0, 17, s.touch ? "Чем выше касание педали, тем сильнее нажатие." : "В меню можно по-прежнему нажимать на экран.", kDim, 19, 350);
        }
        line(-175, 42, 175, 42, IM_COL32(87, 136, 73, 161));
        selector(75, "КЛАВИАТУРА", "ОБЫЧНАЯ", "TITAN 2", s.titan);
    }

    void overlay(ControlsSettings& s) {
        slider(-99, "РАЗМЕР", s.size, 80, 120);
        slider(-45, "НЕПРОЗРАЧНОСТЬ", s.opacity, 20, 90);
        line(-175, -17, 175, -17, IM_COL32(87, 136, 73, 161));
        bool right = !s.leftHanded;
        selector(16, "ПЕДАЛИ", "СЛЕВА", "СПРАВА", right);
        s.leftHanded = !right;
        line(-175, 49, 175, 49, IM_COL32(87, 136, 73, 161));
        check(-117, "ПЕРЕДАЧИ", s.gears);
        check(4, "СИГНАЛ", s.horn);
        check(125, "РУЧНИК", s.handbrake);
    }

    void bindings() {
        if (!PadProfile()) {
            text(0, -42, "Нет активного геймпада", kSelected, 24, 331);
            text(0, 3, "Подключите его и включите режим «Авто».", kWhite, 19, 338);
            text(0, 48, "В рейсе удерживайте View или Menu для подсказки.", kDim, 18, 336);
            return;
        }
        if (!editor.loaded) {
            for (auto& b : kBindings) editor.codes[b.action] = gMenuControls->GetAltBinding(b.action);
            editor.loaded = true;
        }
        if (button(-146, -108, 57, 27, "<")) FlipPage(-1);
        if (button(146, -108, 57, 27, ">")) FlipPage(1);
        const char* headings[] = {"1/4   РЕЙС И ГРУЗ", "2/4   СВЯЗЬ И МЕНЮ", "3/4   КАБИНА И КПП", "4/4   ПЕРЕДАЧИ"};
        text(0, -108, headings[editor.page], kWhite, 21, 217);
        for (int i = 0; i < kPageSize; ++i) {
            const auto& b = kBindings[editor.page * kPageSize + i];
            const float x = i % 2 ? 91.f : -91.f, y = -73 + (i / 2) * 36;
            const bool selected = editor.selected == b.action;
            if (hit(x, y, 177, 36, b.label)) {
                if (editor.selected < 0) editor.selected = b.action;
                else {
                    if (editor.selected != b.action) {
                        std::swap(editor.codes[editor.selected], editor.codes[b.action]);
                        editor.changed = true;
                    }
                    editor.selected = -1;
                }
            }
            key(x, y, 173, 32, 6, selected, ImGui::IsItemActive());
            const int code = editor.codes[b.action];
            text(x - 51, y, ButtonName(code), selected ? kSelected : kGreen, 19, 63);
            line(x - 17, y - 10, x - 17, y + 10, IM_COL32(92, 145, 78, 161));
            if (NeedsHold(b.action)) {
                text(x + 33, y - 6, b.label, kWhite, 17, 93);
                text(x + 33, y + 7, "держать 1 с", kSelected, 13, 90);
            } else text(x + 33, y, b.label, kWhite, 18, 93);
        }
        text(0, 62, editor.selected < 0 ? "Выберите две команды для обмена кнопками" :
             "Теперь выберите вторую команду", editor.selected < 0 ? kDim : kSelected, 17, 347);
        text(-81, 89, "LB / RB   листать", kDim, 18, 163);
        if (button(92, 89, 154, 28, "ПО УМОЛЧАНИЮ")) {
            for (auto& b : kBindings) editor.codes[b.action] = b.code;
            editor.changed = true;
            editor.selected = -1;
        }
    }

    void gamepad(ControlsSettings& s) {
        using namespace platform;
        const auto& pad = GamepadSample();
        if (editor.vibration) {
            const bool available = MobileGamepadHasRumble();
            const auto time = SDL_GetTicks();
            text(0, -108, "ВИБРАЦИЯ ГЕЙМПАДА", kWhite, 23, 330);
            const bool wasOn = s.padRumble;
            selector(-65, "ОТДАЧА", "ВЫКЛ.", "ВКЛ.", s.padRumble);
            const int strength = s.padStrength;
            slider(-14, "СИЛА", s.padStrength, 0, 100, "%", 5);
            if (strength != s.padStrength || wasOn != s.padRumble || !available) StopTest();
            const bool enabled = available && s.padRumble && s.padStrength > 0;
            if (button(0, 39, 200, 39, "ПРОВЕРИТЬ", enabled && editor.testedUntil > time) && enabled) {
                editor.testFailed = !TestMobileRumble(s.padStrength * .01f, 450);
                editor.testedUntil = time + 1450;
                SDL_Log("Gamepad rumble test %d%%: %s", s.padStrength, editor.testFailed ? "failed" : "sent");
            }
            const char* status = !MobileGamepadId() ? "Подключите геймпад." : !available ? "Геймпад не поддерживает вибрацию." :
                !enabled ? "Включите отдачу и увеличьте силу." :
                editor.testedUntil <= time ? "Один короткий импульс на обоих моторах." :
                editor.testFailed ? "Не удалось запустить вибрацию." : "Импульс отправлен";
            text(0, 84, status, editor.testedUntil > time ? kSelected : kDim, 19, 343);
            return;
        }
        if (editor.scheme) {
            bindings();
            return;
        }
        const char* name = MobileGamepadName();
        const bool present = name && *name;
        const auto light = present ? kGreen : kDim;
        draw->AddCircleFilled(pos(-163, -110), 6 * u, IM_COL32(28, 63, 24, 255));
        draw->AddCircleFilled(pos(-163, -110), 3.5f * u, light);
        text(-55, -110, present ? name : "Нет геймпада", present ? kWhite : kDim, 21, 194);
        if (button(112, -109, 120, 32, "ВИБРАЦИЯ")) editor.vibration = true;
        if (HasTouchScreen()) selector(-68, "ПОДКЛЮЧЕНИЕ", "ВЫКЛ.", "АВТО", s.gamepad);
        else text(0, -68, "Подключение геймпада автоматически", kGreen, 19, 339);
        slider(-19, "МЁРТВАЯ ЗОНА", s.stickZone, 0, 30);
        line(-175, 6, 175, 6, IM_COL32(87, 136, 73, 161));
        auto meter = [&](float x, const char* label, float value, bool center) {
            text(x, 27, label, std::abs(value) > .01f ? kSelected : kWhite, 19, 110);
            gradient(x, 50, 105, 14, 3, kDark, IM_COL32(55, 85, 43, 255));
            line(x - 50, 50, x + 50, 50, kDark, 9);
            const float p = center ? x : x - 49, end = p + value * (center ? 49 : 98);
            line(p, 50, end, 50, kGreen, 6);
            if (center) line(end, 42, end, 58, kSelected, 3);
        };
        meter(-118, "LT   ТОРМОЗ", ApplyTriggerResponse(pad.mPadAxis[kPadAxisLeftTrigger] * .001f), false);
        meter(0, "LS   РУЛЬ", ApplyStickResponse(pad.mPadAxis[kPadAxisLeftX] * .001f, s.stickZone * .01f), true);
        meter(118, "RT   ГАЗ", ApplyTriggerResponse(pad.mPadAxis[kPadAxisRightTrigger] * .001f), false);
        if (HasTouchScreen()) selector(83, "НА ЭКРАНЕ", "СКРЫТЬ", "КНОПКИ", s.padOverlay);
        else text(0, 83, "Для подсказок удерживайте View или Menu", kDim, 19, 346);
    }

    void pauseBezel() {
        // В рейсе маски главного меню нет. Рисуем отдельный прибор
        // поверх замороженного кадра, не обращаясь к выгруженным текстурам.
        auto disc = [&](float radius, ImU32 top, ImU32 bottom) {
            const int start = draw->VtxBuffer.Size;
            draw->AddCircleFilled(origin, radius * u, top, 128);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(draw, start, draw->VtxBuffer.Size, pos(-radius * .4f, -radius), pos(radius * .4f, radius), top, bottom);
        };
        disc(248, IM_COL32(13, 14, 11, 255), kDark);
        disc(246, IM_COL32(255, 244, 211, 255), IM_COL32(70, 63, 52, 255));
        disc(243, IM_COL32(95, 87, 76, 255), IM_COL32(226, 208, 175, 255));
        disc(237, IM_COL32(42, 36, 29, 255), IM_COL32(255, 249, 228, 255));
        disc(235, kDark, IM_COL32(32, 38, 19, 255));
        draw->AddCircle(origin, 231 * u, IM_COL32(0, 2, 0, 185), 128, 5 * u);
        for (int d : {-1, 1}) {
            for (int i = -10; i <= 10; ++i) {
                const float a = i * .041f;
                const float x = d * std::cos(a), y = std::sin(a);
                const float radius = i % 5 ? 218 : 210;
                line(224 * x, 224 * y, radius * x, radius * y, i % 5 ? IM_COL32(125, 132, 97, 190) : kDim, 1.4f);
            }
        }
    }

    void display() {
        // Заменяем только таблицу назначений в середине, оставляем фон
        // меню, эмблему и металлическое кольцо текущего набора.
        gradient(0, -11, 378, 246, 4, IM_COL32(13, 26, 17, 255), IM_COL32(22, 30, 15, 255));
        const auto shade = IM_COL32(0, 3, 0, 130);
        draw->AddRectFilledMultiColor(pos(-186, -131), pos(-140, 109), shade, 0, 0, shade);
        draw->AddRectFilledMultiColor(pos(140, -131), pos(186, 109), 0, shade, shade, 0);
        for (int y = -129; y < 111; y += 3)
            line(-186, y, 186, y, IM_COL32(0, 4, 0, 52), .85f);
        rim(0, -11, 377, 245, 4, IM_COL32(0, 7, 0, 255), 3);
        rim(0, -11, 375, 243, 4, IM_COL32(102, 171, 90, 192), 1.2f);
        text(0, -193, "УПРАВЛЕНИЕ", kWhite, 24, 168);
        for (int d : {-1, 1}) {
            const float x = 127 * d;
            if (hit(x, -156, 44, 43, d < 0 ? "prev" : "next"))
                StepControlsTab(d);
            if (editor.inPause) {
                draw->AddCircleFilled(pos(x, -156), 14 * u, IM_COL32(11, 55, 20, 255));
                draw->AddCircle(pos(x, -156), 14 * u, kGreen, 0, u);
            }
            const auto c = ImGui::IsItemActive() ? kSelected : kGreen;
            draw->AddTriangleFilled(pos(x + d * 7, -156), pos(x - d * 5, -163), pos(x - d * 5, -149), c);
        }
        const char* tabs[] = {"ВОЖДЕНИЕ", "КНОПКИ", "ГЕЙМПАД"};
        if (editor.inPause)
            key(0, -156, 210, 29, 6, false, false);
        for (int i = 0; i < 3; ++i) {
            const float x = (i - 1) * 69.f;
            if (hit(x, -156, 69, 43, tabs[i])) StepControlsTab(i - editor.tab);
            if (i == editor.tab)
                gradient(x, -156, 68, 25, 4, IM_COL32(50, 85, 29, 255), IM_COL32(12, 31, 9, 255));
            text(x, -156, tabs[i], i == editor.tab ? kSelected : kGreen, 18.5f, 64);
        }
        ImGui::PushID(editor.tab);
        if (editor.tab == 2)
            gamepad(editor.draft);
        else if (editor.tab == 1)
            overlay(editor.draft);
        else
            driving(editor.draft);
        ImGui::PopID();
        if (editor.failed) {
            text(0, 134, "Ошибка записи настроек", kSelected, 20, 245);
        } else if (editor.tab == 2) {
            if (button(0, 134, 212, 37, editor.scheme || editor.vibration ? "К НАСТРОЙКАМ" : "НАЗНАЧЕНИЯ")) {
                StopTest();
                editor.scheme = !editor.scheme && !editor.vibration;
                editor.selected = -1;
                editor.vibration = false;
            }
        } else if (button(0, 134, 212, 37, editor.inPause ? "КОРОБКА ПЕРЕДАЧ" : "НАЗНАЧЕНИЯ КЛАВИШ")) {
            editor.action = Action::Original;
        }
        // На подложке штатного редактора здесь одна клавиша. Закрываем
        // её светящийся контур общей выемкой для пары кнопок.
        if (!editor.inPause)
            gradient(0, 186, 178, 61, 29, kDark, IM_COL32(0, 2, 0, 255));
        if (button(-65, 184, 121, 43, "ОТМЕНА"))
            editor.action = Action::Cancel;
        if (button(65, 184, 121, 43, "ПРИМЕНИТЬ", true))
            editor.action = Action::Save;
    }
};
} // namespace

void OpenControls(bool inPause) {
    editor         = {};
    editor.draft   = gControlsSettings;
    editor.inPause = inPause;
    if (!platform::HasTouchScreen()) editor.draft.gamepad = true;
    if (editor.draft.gamepad && platform::MobileGamepadId()) editor.tab = 2;
    editor.open    = true;
}

void StepControlsTab(int direction) {
    StopTest();
    editor.selected = -1;
    editor.vibration = false;
    editor.tab = (editor.tab + direction + 3) % 3;
    editor.scheme = false;
}

void StepGamepadPage(int direction) {
    if (editor.scheme) FlipPage(direction);
    else StepControlsTab(direction);
}

bool ControlsOpen() {
    return editor.open;
}

void DismissControls() {
    StopTest();
    editor.open   = false;
    editor.action = Action::None;
}

// И рисование, и маршрутизация ввода учитывают поля кадра. В заезде
// диалог остаётся модальным, в главном меню доступны боковые кнопки.
static Panel MainPanel(ImDrawList* draw = nullptr, ImFont* font = nullptr) {
    const auto scale = ImGui::GetIO().DisplayFramebufferScale;
    const float w = gFrameViewWidth / scale.x, h = gFrameViewHeight / scale.y;
    return {draw, font, {gFrameViewX / scale.x + w / 2, gFrameViewY / scale.y + 327 * h / 600}, std::min(w / 800, h / 600)};
}

static bool InPause() {
    return gTheGame && gTheGame->mMenuInGamePause && gGameApp.mInputScreen == gTheGame->mMenuInGamePause;
}

static void DrawPauseButtons(ImFont* font) {
    if (!InPause())
        return;
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    const float u     = std::min(size.x / 800, size.y / 540);
    const ImVec2 center {size.x / 2, 73 * u};
    ImGui::SetNextWindowPos({center.x - 194 * u, center.y - 36 * u});
    ImGui::SetNextWindowSize({388 * u, 72 * u});
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##MobilePause", nullptr, flags)) {
        Panel panel {ImGui::GetWindowDrawList(), font, center, u};
        if (panel.button(-94, 0, 174, 53, "ПРОДОЛЖИТЬ", true))
            editor.action = Action::Resume;
        if (panel.button(94, 0, 174, 53, "УПРАВЛЕНИЕ"))
            editor.action = Action::Open;
    }
    ImGui::End();
}

// Настройки экрана, рейса и интерфейса остаются общими с ПК.
// Меняем размер и оформление только внутри этого окна на Android.
void DrawSettings(ImFont* font) {
    constexpr auto field    = IM_COL32(27, 49, 29, 246);
    constexpr auto hover    = IM_COL32(53, 87, 42, 255);
    constexpr auto selected = IM_COL32(56, 103, 47, 255);
    constexpr auto edge     = IM_COL32(105, 156, 87, 224);
    constexpr struct {
        ImGuiCol slot;
        ImU32 value;
    } colors[] = {
        {ImGuiCol_Text, kWhite},
        {ImGuiCol_TextDisabled, kDim},
        {ImGuiCol_Border, edge},
        {ImGuiCol_PopupBg, kDark},
        {ImGuiCol_FrameBg, field},
        {ImGuiCol_FrameBgHovered, hover},
        {ImGuiCol_FrameBgActive, selected},
        {ImGuiCol_Button, field},
        {ImGuiCol_ButtonHovered, hover},
        {ImGuiCol_ButtonActive, selected},
        {ImGuiCol_Header, field},
        {ImGuiCol_HeaderHovered, hover},
        {ImGuiCol_HeaderActive, selected},
        {ImGuiCol_CheckMark, kSelected},
        {ImGuiCol_SliderGrab, kGreen},
        {ImGuiCol_SliderGrabActive, kSelected},
        {ImGuiCol_Tab, field},
        {ImGuiCol_TabDimmed, field},
        {ImGuiCol_TabHovered, hover},
        {ImGuiCol_TabSelected, selected},
        {ImGuiCol_TabDimmedSelected, selected},
        {ImGuiCol_TabSelectedOverline, kGreen},
        {ImGuiCol_TabDimmedSelectedOverline, kGreen},
    };
    const auto size        = ImGui::GetIO().DisplaySize;
    const float h          = InPause() ? std::min(size.x / 41, size.y / 30) : MainPanel().u * 15.5f;
    const float savedScale = font->Scale;
    font->Scale            = std::max(1.0f, h) / font->FontSize;
    for (auto color : colors)
        ImGui::PushStyleColor(color.slot, color.value);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {h * .32f, h * .21f});
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, std::max(1.0f, h * .04f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, h * .18f);
    ImGui::PushStyleVar(ImGuiStyleVar_GrabRounding, h * .12f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {h * .35f, h * .31f});
    DrawGraphicsSettingsWindow(font);
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor(IM_ARRAYSIZE(colors));
    font->Scale = savedScale;
    DrawPauseButtons(font);
}

bool CapturesPointer(float x, float y) {
    // У касания нет предварительного наведения. WantCaptureMouse может
    // относиться к предыдущему касанию на другой стороне экрана.
    if (ImGui::IsAnyItemActive() || ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
        return true;
    if (editor.open) {
        if (editor.inPause)
            return true;
        const auto panel = MainPanel();
        const float dx = x - panel.origin.x, dy = y - panel.origin.y;
        return dx * dx + dy * dy <= 240 * 240 * panel.u * panel.u;
    }
    ImGuiWindow* window = nullptr;
    ImGui::FindHoveredWindowEx({x, y}, true, &window, nullptr);
    return window != nullptr;
}

bool HandleControlsEvent(const void* event) {
    if (!editor.open)
        return false;
    const auto& e = *static_cast<const SDL_Event*>(event);
    if (e.type == SDL_EVENT_KEY_DOWN && (e.key.scancode == SDL_SCANCODE_ESCAPE || e.key.scancode == SDL_SCANCODE_AC_BACK)) {
        if (editor.scheme && editor.selected >= 0) editor.selected = -1;
        else if (editor.scheme || editor.vibration) StepControlsTab(0);
        else editor.action = Action::Cancel;
    }
    ImGui_ImplSDL3_ProcessEvent(&e);
    if (e.type == SDL_EVENT_MOUSE_MOTION)
        return CapturesPointer(e.motion.x, e.motion.y);
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_UP)
        return CapturesPointer(e.button.x, e.button.y);
    return e.type == SDL_EVENT_MOUSE_WHEEL || e.type == SDL_EVENT_KEY_DOWN ||
           e.type == SDL_EVENT_KEY_UP || e.type == SDL_EVENT_TEXT_INPUT;
}

void DrawControls(ImFont* font) {
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 size = io.DisplaySize;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(size);
    const auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    if (ImGui::Begin("##MobileControls", nullptr, flags)) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        if (editor.inPause) {
            const float u = std::min(size.x, size.y) / 514;
            const ImVec2 center {size.x / 2, size.y / 2};
            draw->AddRectFilled({0, 0}, size, IM_COL32(0, 4, 0, 159));
            Panel panel {draw, font, center, u};
            panel.pauseBezel();
            panel.display();
        } else {
            auto panel = MainPanel(draw, font);
            if (panel.u > 0)
                panel.display();
        }
    }
    ImGui::End();
}

// Смена устройства и переходы между экранами происходят вне отрисовки.
void ApplyControls() {
    const auto action = editor.action;
    editor.action     = Action::None;
    if (action == Action::None)
        return;
    if (!editor.open) {
        if (InPause()) {
            if (action == Action::Resume)
                gTheGame->PauseMenuCommand(MenuInGamePause::kBtnEscape);
            if (action == Action::Open)
                OpenControls(true);
        }
        return;
    }
    StopTest();
    if (action == Action::Save) {
        if (editor.changed && !PadProfile()) {
            editor.failed = true;
            return;
        }
        const auto previous = gControlsSettings;
        gControlsSettings   = editor.draft;
        if (!SaveSettings()) {
            gControlsSettings = previous;
            editor.failed     = true;
            return;
        }
        if (editor.changed) gMenuControls->SaveMobileBindings(editor.codes.data());
        gTouchControls.ApplySettings();
        platform::ApplyTitanKeyboard();
        gMenuControls->ApplyMobileInput();
        if (gViewerInstance)
            gViewerInstance->ApplyCabInputFlags();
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
