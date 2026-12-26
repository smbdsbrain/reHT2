#pragma once
#include "core/config/Section.h"

// Пыль из-под колёс на грунте: файл config/dev/dust.json
struct DustSettings : config::Section<DustSettings> {
    CONFIG_FIELD(float, fullShake, 0.4f, ::config::Meta{}.WithMin(0.01).WithMax(2.0).WithLabel("Тряска полной пыли").WithTooltip("Тряска колеса на грунте, при которой пыль идёт в полную силу (тяжёлая машина быстрее 15 м/с)").WithFormat("%.2f"))
    CONFIG_FIELD(float, ratePerWheel, 12.0f, ::config::Meta{}.WithMin(0.0).WithMax(100.0).WithLabel("Клубов в секунду").WithTooltip("Клубов в секунду от одного колеса при полной тряске").WithFormat("%.1f"))
    CONFIG_FIELD(float, lifetime, 1.2f, ::config::Meta{}.WithMin(0.05).WithMax(10.0).WithLabel("Время жизни, с").WithTooltip("Время жизни клуба").WithFormat("%.2f"))
    CONFIG_FIELD(float, startHeight, 1.0f, ::config::Meta{}.WithMin(0.05).WithMax(20.0).WithLabel("Высота при рождении, м").WithTooltip("Высота клуба при рождении; ширина вдвое больше").WithFormat("%.2f"))
    CONFIG_FIELD(float, endHeight, 3.2f, ::config::Meta{}.WithMin(0.05).WithMax(40.0).WithLabel("Высота в конце, м").WithTooltip("Высота клуба в конце жизни; ширина вдвое больше").WithFormat("%.2f"))
    CONFIG_FIELD(float, sizeSpread, 0.5f, ::config::Meta{}.WithMin(0.0).WithMax(4.0).WithLabel("Разброс размера").WithTooltip("Случайная прибавка к размеру клуба, доля сверху").WithFormat("%.2f"))
    CONFIG_FIELD(float, minSizeScale, 0.6f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Размер при слабой тряске").WithTooltip("Доля размера клуба при самой слабой тряске").WithFormat("%.2f"))
    CONFIG_FIELD(float, driftSpeed, 0.7f, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Снос, м/с").WithTooltip("Скорость сноса клуба вбок от колеса").WithFormat("%.2f"))
    CONFIG_FIELD(float, swirlRadius, 0.3f, ::config::Meta{}.WithMin(0.0).WithMax(5.0).WithLabel("Радиус вращения, м").WithTooltip("Радиус вращения клуба вокруг оси сноса").WithFormat("%.2f"))
};

inline DustSettings gDustSettings;
