#pragma once
#include "core/DisplaySettings.h"
#include "core/config/Section.h"
#include "game/ai/CareerSettings.h"
#include "game/effects/EffectsUserSettings.h"
#include "game/tasks/viewer/CameraSettings.h"
#include "game/vehicle/TrafficSettings.h"
#include "graphics/frame/ReflectionUserSettings.h"
#include "graphics/frame/ShadowUserSettings.h"
#include "input/ControlsSettings.h"
#include "net/NetSettings.h"
#include "ui/hud/HudSettings.h"

// Качество картинки: группа graphics.quality
struct GraphicsQualitySettings : config::Section<GraphicsQualitySettings, config::Scope::User> {
    CONFIG_FIELD(DisplaySettings::Lighting, lighting, DisplaySettings::Lighting::Deferred, ::config::Meta{}.WithLabel("Освещение").WithTooltip("deferred - улучшенная графика, forward - классическая картинка. Действует со следующего запуска; на GLES всегда forward").WithNames(DisplaySettings::kLightingNames))
};

// Графика: группа graphics
struct GraphicsUserSettings : config::Section<GraphicsUserSettings, config::Scope::User> {
    CONFIG_FIELD(DisplaySettings, display, {}, ::config::Meta{}.WithLabel("Вывод"))
    CONFIG_FIELD(GraphicsQualitySettings, quality, {}, ::config::Meta{}.WithLabel("Качество"))
    CONFIG_FIELD(ShadowUserSettings, shadows, {}, ::config::Meta{}.WithLabel("Тени"))
    CONFIG_FIELD(ReflectionUserSettings, reflections, {}, ::config::Meta{}.WithLabel("Отражения"))
};

// Выбор игрока: корень файла config/settings.json. Пишут окно выбора при старте, окно
// настроек графики и отладочная панель
struct UserSettings : config::Section<UserSettings, config::Scope::User> {
    CONFIG_FIELD(GraphicsUserSettings, graphics, {}, ::config::Meta{}.WithLabel("Графика"))
    CONFIG_FIELD(CameraSettings, camera, {}, ::config::Meta{}.WithLabel("Камера"))
    CONFIG_FIELD(TrafficSettings, traffic, {}, ::config::Meta{}.WithLabel("Трафик"))
    CONFIG_FIELD(CareerSettings, career, {}, ::config::Meta{}.WithLabel("Карьера"))
    CONFIG_FIELD(EffectsUserSettings, effects, {}, ::config::Meta{}.WithLabel("Эффекты"))
    CONFIG_FIELD(HudSettings, hud, {}, ::config::Meta{}.WithLabel("Интерфейс"))
    CONFIG_FIELD(ControlsSettings, controls, {}, ::config::Meta{}.WithLabel("Управление"))
    CONFIG_FIELD(NetSettings, net, {}, ::config::Meta{}.WithLabel("Сеть"))

    // Умолчания, у SSR - по уровню отражений
    UserSettings MakeBaseline() const;
};

extern UserSettings gUserSettings;
extern GraphicsQualitySettings& gGraphicsQuality;
