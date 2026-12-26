#pragma once
#include "core/config/Section.h"

// Обзор из кабины клавишами "камера ближе/дальше": файл config/dev/cabview.json.
// Обзор - ключ EFFECTS/xpyramid в truck.ini: ширина пирамиды вида на единице
// расстояния у кадра 4:3, высота - 3/4 от неё
struct CabViewSettings : config::Section<CabViewSettings> {
    CONFIG_FIELD(double, zoomMin, 1.0, ::config::Meta{}.WithMin(0.1).WithMax(10.0).WithLabel("Обзор: минимум").WithTooltip("Самый узкий обзор из кабины (xpyramid). В оригинале 1.2").WithFormat("%.2f").WithSliderMax(4.0))
    CONFIG_FIELD(double, zoomMax, 4.0, ::config::Meta{}.WithMin(0.1).WithMax(10.0).WithLabel("Обзор: максимум").WithTooltip("Самый широкий обзор из кабины (xpyramid). В оригинале 2.0").WithFormat("%.2f").WithSliderMax(4.0))
    CONFIG_FIELD(double, zoomSpeed, 0.2, ::config::Meta{}.WithMin(0.01).WithMax(5.0).WithLabel("Скорость, в секунду").WithTooltip("На сколько меняется xpyramid за секунду удержания клавиши. В оригинале 0.2").WithFormat("%.2f").WithSliderMax(1.0))

    void Sanitize() {
        if (zoomMax < zoomMin) {
            zoomMax = zoomMin;
        }
    }
};

inline CabViewSettings gCabViewSettings;
