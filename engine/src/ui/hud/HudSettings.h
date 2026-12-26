#pragma once
#include "core/config/Section.h"

// Интерфейс заезда: группа hud файла config/settings.json
struct HudSettings : config::Section<HudSettings, config::Scope::User> {
    // Мельче шрифты строки на кадрах ниже 1200 не читаются; при наибольшем масштабе на 1080p
    // самая узкая раскладка строки занимает всю ширину кадра
    static constexpr double kTopBarScaleMin = 0.75;
    static constexpr double kTopBarScaleMax = 3.0;

    CONFIG_FIELD(double, topBarScale, 1.0, ::config::Meta{}.WithMin(kTopBarScaleMin).WithMax(kTopBarScaleMax).WithLabel("Масштаб верхней строки").WithTooltip("Размер верхней строки приборов относительно автоматического: на кадрах выше 1200 строка растёт с высотой кадра. 3D-вид начинается под строкой. Строка, которой не хватает ширины кадра, складывается, как в оригинале на малых разрешениях").WithFormat("%.2f"))

    // 1 - кадр оригинала под строкой заполняет высоту кадра: мельче внизу
    // осталось бы пустое место. Наибольший предел - у набора 1600x1200, на кадре предел
    // свой
    static constexpr double kSideScaleMin = 1.0;
    static constexpr double kSideScaleMax = 2.65;

    CONFIG_FIELD(double, sideScale, 1.0, ::config::Meta{}.WithMin(kSideScaleMin).WithMax(kSideScaleMax).WithLabel("Масштаб боковых панелей").WithTooltip("Размер боковых панелей, панелей F1-F3 и меню заезда относительно автоматического: кадр оригинала для набора графики интерфейса по высоте кадра под верхней строкой. Крупнее - панели по середине кадра под строкой, верх и низ их фона за краем. Предел по кадру: видно не меньше, чем на 640x480").WithFormat("%.2f"))

    // 1 - строка во всю ширину кадра шире 1600, на остальных - как в оригинале.
    // Наибольший предел - у кадров шириной от 1600, на более узких он меньше
    static constexpr double kBottomScaleMin = 1.0;
    static constexpr double kBottomScaleMax = 2.5;

    CONFIG_FIELD(double, bottomScale, 1.0, ::config::Meta{}.WithMin(kBottomScaleMin).WithMax(kBottomScaleMax).WithLabel("Масштаб строки сообщений").WithTooltip("Размер строки сообщений внизу кадра относительно автоматического: на кадрах шире 1600 строка во всю ширину кадра. Крупнее - строка у нижнего края по центру, края её фона за кадром. Предел по кадру: видно не меньше, чем на 640x480").WithFormat("%.2f"))

    // Больше 1 полная карта не входит в кадр
    static constexpr double kMapSizeMin = 0.3;
    static constexpr double kMapSizeMax = 1.0;

    CONFIG_FIELD(double, mapSize, 1.0, ::config::Meta{}.WithMin(kMapSizeMin).WithMax(kMapSizeMax).WithLabel("Размер карты").WithTooltip("Размер полной карты: 1 - вписана в кадр. Меньше - карта в левом верхнем углу").WithFormat("%.2f"))

    // При наибольшем размере рамка мини-карты - почти вся высота вида
    static constexpr double kMinimapSizeMin = 0.5;
    static constexpr double kMinimapSizeMax = 1.75;

    CONFIG_FIELD(double, minimapSize, 1.0, ::config::Meta{}.WithMin(kMinimapSizeMin).WithMax(kMinimapSizeMax).WithLabel("Размер мини-карты").WithTooltip("Размер рамки мини-карты: 1 - половина высоты вида. Масштаб дорог в ней не меняется, видно больше или меньше окрестностей").WithFormat("%.2f"))

    static constexpr double kMapLineScaleMin = 0.5;
    static constexpr double kMapLineScaleMax = 4.0;

    CONFIG_FIELD(double, mapLineScale, 1.0, ::config::Meta{}.WithMin(kMapLineScaleMin).WithMax(kMapLineScaleMax).WithLabel("Толщина линий карты").WithTooltip("Толщина дорог и рамки карты относительно автоматической: на кадрах выше 1200 линии растут с высотой кадра").WithFormat("%.2f"))

    static constexpr double kMapIconScaleMin = 0.5;
    static constexpr double kMapIconScaleMax = 3.0;

    CONFIG_FIELD(double, mapIconScale, 1.0, ::config::Meta{}.WithMin(kMapIconScaleMin).WithMax(kMapIconScaleMax).WithLabel("Масштаб иконок карты").WithTooltip("Размер иконок и подписей карты относительно автоматического: на кадрах выше 1200 они растут с высотой кадра").WithFormat("%.2f"))
};

extern HudSettings& gHudSettings;
