#pragma once
#include "core/config/Section.h"

// ABS, купленный на СТО: файл config/dev/abs.json
struct AbsSettings : config::Section<AbsSettings> {
    CONFIG_FIELD(float, gripShare, 0.9f, ::config::Meta{}.WithMin(0.1).WithMax(1.0).WithLabel("Доля сцепления").WithTooltip("Доля сцепления колеса, на которой ABS держит тормозное усилие сверх сцепления").WithFormat("%.2f"))
    CONFIG_FIELD(float, minSpeed, 1.0f, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Скорость выключения, м/с").WithTooltip("Ниже этой скорости ABS не вмешивается: колесо блокируется, и машина стоит на тормозе").WithFormat("%.2f"))
};

inline AbsSettings gAbsSettings;
