#pragma once
#include "core/config/Section.h"
#include "game/weather/WeatherProfiles.h"

#include <array>

// Цвет слота профиля: R G B, как в weather.ini (0..255)
using WeatherColor = std::array<int32, 3>;

// Восемь цветовых слотов: качество погоды x фаза суток
struct WeatherColorSlots : config::Section<WeatherColorSlots> {
    CONFIG_FIELD(WeatherColor, badNight, {}, ::config::Meta{}.WithLabel("Плохая погода, ночь"))
    CONFIG_FIELD(WeatherColor, badSunrise, {}, ::config::Meta{}.WithLabel("Плохая погода, восход"))
    CONFIG_FIELD(WeatherColor, badDay, {}, ::config::Meta{}.WithLabel("Плохая погода, день"))
    CONFIG_FIELD(WeatherColor, badSunset, {}, ::config::Meta{}.WithLabel("Плохая погода, закат"))
    CONFIG_FIELD(WeatherColor, goodNight, {}, ::config::Meta{}.WithLabel("Хорошая погода, ночь"))
    CONFIG_FIELD(WeatherColor, goodSunrise, {}, ::config::Meta{}.WithLabel("Хорошая погода, восход"))
    CONFIG_FIELD(WeatherColor, goodDay, {}, ::config::Meta{}.WithLabel("Хорошая погода, день"))
    CONFIG_FIELD(WeatherColor, goodSunset, {}, ::config::Meta{}.WithLabel("Хорошая погода, закат"))
};

// Четыре скалярных слота: качество погоды x ночь или день
struct WeatherScalarSlots : config::Section<WeatherScalarSlots> {
    CONFIG_FIELD(float, badNight, {}, ::config::Meta{}.WithLabel("Плохая погода, ночь"))
    CONFIG_FIELD(float, badDay, {}, ::config::Meta{}.WithLabel("Плохая погода, день"))
    CONFIG_FIELD(float, goodNight, {}, ::config::Meta{}.WithLabel("Хорошая погода, ночь"))
    CONFIG_FIELD(float, goodDay, {}, ::config::Meta{}.WithLabel("Хорошая погода, день"))
};

// Профиль [WEATHERn] weather.ini: явления, семь цветовых групп и три скалярных
struct WeatherProfile : config::Section<WeatherProfile> {
    CONFIG_FIELD(bool, rain, true, ::config::Meta{}.WithLabel("Дождь"))
    CONFIG_FIELD(bool, sun, true, ::config::Meta{}.WithLabel("Солнце на небе"))
    CONFIG_FIELD(bool, thunder, true, ::config::Meta{}.WithLabel("Гроза"))
    CONFIG_FIELD(WeatherColorSlots, fog, {}, ::config::Meta{}.WithLabel("Туман"))
    CONFIG_FIELD(WeatherColorSlots, sunEnv, {}, ::config::Meta{}.WithLabel("Свет солнца"))
    CONFIG_FIELD(WeatherColorSlots, sunSky, {}, ::config::Meta{}.WithLabel("Лампа неба"))
    CONFIG_FIELD(WeatherColorSlots, sunCloud, {}, ::config::Meta{}.WithLabel("Лампа облаков"))
    CONFIG_FIELD(WeatherColorSlots, skyAmbient, {}, ::config::Meta{}.WithLabel("Эмбиент неба"))
    CONFIG_FIELD(WeatherColorSlots, envAmbient, {}, ::config::Meta{}.WithLabel("Эмбиент сцены"))
    CONFIG_FIELD(WeatherColorSlots, moon, {}, ::config::Meta{}.WithLabel("Луна"))
    CONFIG_FIELD(WeatherScalarSlots, farPlane, {}, ::config::Meta{}.WithLabel("Дальняя плоскость").WithTooltip("Доля дальней границы тумана"))
    CONFIG_FIELD(WeatherScalarSlots, fogNear, {}, ::config::Meta{}.WithLabel("Ближняя граница тумана"))
    CONFIG_FIELD(WeatherScalarSlots, fogFar, {}, ::config::Meta{}.WithLabel("Дальняя граница тумана"))
};

// Профили погоды отложенного освещения: файл config/dev/weather.json. Отсчёт - профили
// weather.ini: в файле только отличия от них
struct WeatherSettings : config::Section<WeatherSettings> {
    using Profiles = std::array<WeatherProfile, kWeatherProfileCount>;

    CONFIG_FIELD(Profiles, profiles, {}, ::config::Meta{}.WithLabel("Профили"))

    WeatherSettings MakeBaseline() const;
    // Таблицы погоды (gWeather*) в профили и обратно
    void CaptureTables();
    void ApplyToTables() const;
};

inline WeatherSettings gWeatherDeferred;

// Профили weather.ini; таблицы погоды при этом не меняются
const WeatherSettings& GetWeatherIniProfiles();
// Профили файла ini в settings, таблицы погоды не меняются
void ReadWeatherIniProfiles(const char* fileName, WeatherSettings& settings);
