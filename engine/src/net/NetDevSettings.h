#pragma once
#include "core/config/Section.h"

// Сетевая игра, параметры разработчика: файл config/dev/net.json
struct NetDevSettings : config::Section<NetDevSettings> {
    CONFIG_FIELD(uint32, sendRate, 30, ::config::Meta{}.WithMax(1000).WithLabel("Рассылок в секунду").WithTooltip("Рассылок состояния мира в секунду; 0 - каждый кадр"))
    CONFIG_FIELD(bool, log, true, ::config::Meta{}.WithLabel("Журнал сети").WithTooltip("Файл net_log_<номер процесса>.txt в каталоге данных"))
};

inline NetDevSettings gNetDevSettings;
