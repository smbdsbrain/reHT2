#pragma once
#include "core/common.h"

#include <limits>
#include "core/Span.h"

namespace config {

// Вид поля в автоматической панели; Auto - по типу: флажок, ползунок при
// заданном диапазоне, иначе поле ввода; перечисление - выпадающий список
enum class Ui : uint8 {
    Auto,
    Slider,
    // Ползунок с логарифмической шкалой
    Log,
    Drag,
    Input,
    Combo,
    Radio,
    // Три числа - цвет
    Color,
    // Только в файле, в панели не рисуется
    Hidden,
};

// Описание поля настроек: допустимый диапазон (значение вне него при загрузке -
// умолчание и строка в журнал), подписи панели, имена значений перечисления в
// файле (по порядку значений) и вид в панели
struct Meta {
    double min          = -std::numeric_limits<double>::infinity();
    double max          = std::numeric_limits<double>::infinity();
    const char* label   = nullptr;
    const char* tooltip = nullptr;
    reht2::Span<const char* const> names {};
    Ui ui = Ui::Auto;
    // printf-формат числа в панели
    const char* format = nullptr;
    // Края ползунка, когда рабочий диапазон уже допустимого
    double sliderMin = std::numeric_limits<double>::quiet_NaN();
    double sliderMax = std::numeric_limits<double>::quiet_NaN();
    // Ширина элемента панели в высотах шрифта
    float width = 16.0f;

    Meta& WithMin(decltype(min) value) { min = value; return *this; }
    Meta& WithMax(decltype(max) value) { max = value; return *this; }
    Meta& WithLabel(decltype(label) value) { label = value; return *this; }
    Meta& WithTooltip(decltype(tooltip) value) { tooltip = value; return *this; }
    Meta& WithNames(decltype(names) value) { names = value; return *this; }
    Meta& WithUi(decltype(ui) value) { ui = value; return *this; }
    Meta& WithFormat(decltype(format) value) { format = value; return *this; }
    Meta& WithSliderMin(decltype(sliderMin) value) { sliderMin = value; return *this; }
    Meta& WithSliderMax(decltype(sliderMax) value) { sliderMax = value; return *this; }
    Meta& WithWidth(decltype(width) value) { width = value; return *this; }
};

inline Meta MakeMeta() {
    return {};
}

inline Meta MakeMeta(Meta meta) {
    return meta;
}

} // namespace config
