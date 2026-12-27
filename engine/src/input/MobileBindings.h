#pragma once

#include "input/InputManager.h"
#include "input/MobilePadInput.h"

namespace mobile {

struct Binding {
    GameAction action;
    const char* label;
    int code;
};

inline constexpr Binding kBindings[] = {
    {kActionBuy, "Взять / купить", PadCode(Layer::Base, 7)},
    {kActionSell, "Сброс груза", PadCode(Layer::Base, 6)},
    {kActionHandbrake, "Ручник", PadCode(Layer::Base, 0)},
    {kActionHorn, "Сигнал", PadCode(Layer::Base, 1)},
    {kActionStartEngine, "Двигатель", PadCode(Layer::Base, 2)},
    {kActionOutsideView, "Камера", PadCode(Layer::Base, 3)},
    {kActionGearDown, "Передача -", PadCode(Layer::Base, 4)},
    {kActionGearUp, "Передача +", PadCode(Layer::Base, 5)},

    {kActionState, "Статус F3", PadCode(Layer::View, 0)},
    {kActionRadio, "Рация F5", PadCode(Layer::View, 1)},
    {kActionMyCompany, "Фирма F4", PadCode(Layer::View, 2)},
    {kActionScore, "Рейтинг F2", PadCode(Layer::View, 3)},
    {kActionHelp, "Помощь F1", PadCode(Layer::View, 4)},
    {kActionAccel2, "Полный газ", PadCode(Layer::View, 5)},
    {kActionQuickSave, "Сохранить", PadCode(Layer::View, 6)},
    {kActionQuickLoad, "Загрузить", PadCode(Layer::View, 7)},

    {kActionBeams, "Фары", PadCode(Layer::Base, 8)},
    {kActionWiper, "Дворники", PadCode(Layer::Base, 9)},
    {kActionPagerNext, "Пейджер", PadCode(Layer::Base, 10)},
    {kActionAttachTrailer, "Сцепка", PadCode(Layer::Base, 11)},
    {kActionTv, "Зеркало", PadCode(Layer::View, 11)},
    {kActionGearReverse, "Задняя", PadCode(Layer::Menu, 10)},
    {kActionGearNeutral, "Нейтраль", PadCode(Layer::Menu, 9)},
    {kActionGear1, "Передача 1", PadCode(Layer::Menu, 0)},

    {kActionGear2, "Передача 2", PadCode(Layer::Menu, 1)},
    {kActionGear3, "Передача 3", PadCode(Layer::Menu, 2)},
    {kActionGear4, "Передача 4", PadCode(Layer::Menu, 3)},
    {kActionGear5, "Передача 5", PadCode(Layer::Menu, 4)},
    {kActionGear6, "Передача 6", PadCode(Layer::Menu, 5)},
    {kActionGear7, "Передача 7", PadCode(Layer::Menu, 6)},
    {kActionGear8, "Передача 8", PadCode(Layer::Menu, 7)},
    {kActionGear9, "Передача 9", PadCode(Layer::Menu, 8)},
};

inline bool NeedsHold(int action) {
    return action == kActionSell || action == kActionQuickSave || action == kActionQuickLoad;
}

inline const char* ButtonName(int code, bool latin = false) {
    // Подсказки пейджера выводятся шрифтом набора, без декодирования UTF-8.
    static const char* directions[][4] = {
        {"Up", "Down", "Left", "Right"}, {"View+Up", "View+Down", "View+Left", "View+Right"},
        {"Menu+Up", "Menu+Down", "Menu+Left", "Menu+Right"}
    };
    static const char* names[][kKeysPerLayer] = {
        {"A", "B", "X", "Y", "LB", "RB", "L3", "R3", "Вверх", "Вниз", "Влево", "Вправо"},
        {"View+A", "View+B", "View+X", "View+Y", "View+LB", "View+RB", "View+L3", "View+R3",
         "View+вверх", "View+вниз", "View+влево", "View+вправо"},
        {"Menu+A", "Menu+B", "Menu+X", "Menu+Y", "Menu+LB", "Menu+RB", "Menu+L3", "Menu+R3",
         "Menu+вверх", "Menu+вниз", "Menu+влево", "Menu+вправо"}
    };
    for (Layer layer : {Layer::Base, Layer::View, Layer::Menu})
        for (int i = 0; i < kKeysPerLayer; ++i)
            if (PadCode(layer, i) == code)
                return latin && i >= 8 ? directions[static_cast<int>(layer)][i - 8] : names[static_cast<int>(layer)][i];
    if (code == input::PadButtonCode(platform::kPadButtonBack)) return "View";
    return latin ? nullptr : "-";
}

// Дополняем профиль старой версии, сохраняя все уже назначенные кнопки.
inline void CompleteBindings(int* codes) {
    for (auto& b : kBindings) {
        if (codes[b.action] == input::kCodeUnbound ||
            (b.action == kActionTv && codes[b.action] == input::PadButtonCode(platform::kPadButtonStart)))
            codes[b.action] = b.code;
    }
}

} // namespace mobile
