#pragma once
#include "core/config/Section.h"

// Дым из-под шин по проскальзыванию: файл config/dev/tyreSmoke.json
struct TyreSmokeSettings : config::Section<TyreSmokeSettings> {
    CONFIG_FIELD(float, minSlip, 2.0f, ::config::Meta{}.WithMin(0.1).WithMax(20.0).WithLabel("Проскальзывание начала дыма, м/с").WithTooltip("Колесо с меньшим проскальзыванием не дымит").WithFormat("%.1f"))
    CONFIG_FIELD(float, fullSlip, 8.0f, ::config::Meta{}.WithMin(0.2).WithMax(40.0).WithLabel("Проскальзывание полного дыма, м/с").WithTooltip("С этого проскальзывания колесо выпускает полное число клубов, у порога начала - малую долю").WithFormat("%.1f"))
    CONFIG_FIELD(float, puffsPerSecond, 20.0f, ::config::Meta{}.WithMin(0.0).WithMax(100.0).WithLabel("Клубов в секунду на колесо").WithTooltip("Клубов в секунду от одного колеса при полном дыме").WithFormat("%.1f"))
    CONFIG_FIELD(float, holdTime, 0.3f, ::config::Meta{}.WithMin(0.0).WithMax(5.0).WithLabel("Проскальзывание до дыма, с").WithTooltip("Сколько колесо должно скользить, прежде чем пойдёт дым").WithFormat("%.2f"))
};

inline TyreSmokeSettings gTyreSmokeSettings;
