#pragma once
#include "core/config/Section.h"

#include <SDL3/SDL_platform.h>

#if defined(__ANDROID__)
#include "platform/TitanKeyboard.h"
inline const bool kDefaultTouchControls = platform::HasTouchScreen() && !platform::IsTitanPhone();
#elif defined(SDL_PLATFORM_IOS)
inline constexpr bool kDefaultTouchControls = true;
#else
inline constexpr bool kDefaultTouchControls = false;
#endif

// Экранное управление: группа controls файла config/settings.json
struct ControlsSettings : config::Section<ControlsSettings, config::Scope::User> {
    // Сохраняем числовые значения Touch и Tilt старых настроек.
    enum class Steer : uint8 {
        Touch,
        Tilt, // прежний режим акселерометра
        Arrows,
        Gyro,
    };

    static constexpr const char* kSteerNames[] = {"touch", "tilt", "arrows", "gyro"};

    CONFIG_FIELD(bool, touch, kDefaultTouchControls, ::config::Meta{}.WithLabel("Сенсорное управление"))
    CONFIG_FIELD(Steer, steer, Steer::Touch, ::config::Meta{}.WithLabel("Руль").WithNames(kSteerNames))
    CONFIG_FIELD(int32, opacity, 55, ::config::Meta{}.WithMin(20).WithMax(90).WithLabel("Непрозрачность кнопок"))
    CONFIG_FIELD(int32, size, 100, ::config::Meta{}.WithMin(80).WithMax(120).WithLabel("Размер кнопок"))
    CONFIG_FIELD(int32, turnAngle, 35, ::config::Meta{}.WithMin(15).WithMax(60).WithLabel("Полный поворот, градусы"))
    CONFIG_FIELD(bool, leftHanded, false, ::config::Meta{}.WithLabel("Педали слева"))
    CONFIG_FIELD(bool, gears, true, ::config::Meta{}.WithLabel("Передачи"))
    CONFIG_FIELD(bool, horn, true, ::config::Meta{}.WithLabel("Сигнал"))
    CONFIG_FIELD(bool, handbrake, true, ::config::Meta{}.WithLabel("Ручник"))
#ifdef __ANDROID__
    CONFIG_FIELD(bool, titan, platform::IsTitanPhone(), ::config::Meta{}.WithLabel("Клавиатура Titan 2"))
    CONFIG_FIELD(bool, gamepad, true, ::config::Meta{}.WithLabel("Подключать геймпад автоматически"))
    CONFIG_FIELD(bool, padRumble, true, ::config::Meta{}.WithLabel("Вибрация геймпада"))
    CONFIG_FIELD(int32, padStrength, 100, ::config::Meta{}.WithMin(0).WithMax(100).WithLabel("Сила вибрации"))
    CONFIG_FIELD(bool, padOverlay, false, ::config::Meta{}.WithLabel("Кнопки поверх игры с геймпадом"))
    CONFIG_FIELD(int32, stickZone, 12, ::config::Meta{}.WithMin(0).WithMax(30).WithLabel("Мёртвая зона стика"))
#endif
};

extern ControlsSettings& gControlsSettings;
