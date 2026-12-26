#pragma once
#include "core/config/Section.h"

// Сетевая игра, выбор игрока: группа net файла config/settings.json
struct NetSettings : config::Section<NetSettings, config::Scope::User> {
    CONFIG_FIELD(uint32, port, 27877, ::config::Meta{}.WithMin(1).WithMax(65535).WithLabel("Порт").WithTooltip("Порт хоста; поиск в локальной сети идёт на следующий порт"))
};

extern NetSettings& gNetSettings;
