#pragma once
#include "core/config/Section.h"
#include "graphics/frame/BeamShape.h"

#include <array>

using LightColor = std::array<float, 3>;

// Луч фары (ближний или дальний свет), как его настраивает пользователь. Углы -
// в градусах от оси луча
struct BeamSettings : config::Section<BeamSettings> {
    // Сила в середине луча: поверхность, обращённая к фаре, на d м по оси
    // получает яркость / (1 + d^2); 1 - полная освещённость
    CONFIG_FIELD(float, brightness, {}, ::config::Meta{}.WithMin(0.0).WithMax(1000000.0).WithLabel("Яркость").WithTooltip("Сила в середине луча. Стена на 10 м по оси получает яркость / 100 (1 - полная освещённость, больше - насыщение); ровная дорога, на которую луч падает почти по касательной, - в несколько раз меньше").WithUi(config::Ui::Log).WithFormat("%.0f").WithSliderMin(10.0).WithSliderMax(100000.0))
    CONFIG_FIELD(LightColor, color, {}, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Цвет").WithTooltip("Цвет света в линейном пространстве; яркость задаётся отдельно").WithUi(config::Ui::Color))
    // Дальше луч не светит, к ней свет плавно гаснет; середина луча смотрит на
    // дорогу на kBeamAimShare дальности
    CONFIG_FIELD(float, range, {}, ::config::Meta{}.WithMin(5.0).WithMax(1000.0).WithLabel("Дальность, м").WithTooltip("Дальше луч не светит, к этому расстоянию свет плавно гаснет. Середина луча смотрит на дорогу примерно на 3/8 дальности: больше дальность - дальше яркая часть пятна").WithFormat("%.0f").WithSliderMin(10.0).WithSliderMax(400.0))
    // Полуугол влево и вправо, края гаснут плавно
    CONFIG_FIELD(float, width, {}, ::config::Meta{}.WithMin(1.0).WithMax(80.0).WithLabel("Ширина, градусы").WithTooltip("Полуугол луча влево и вправо от оси. В полную силу луч светит в трети этого угла, к краю плавно гаснет").WithFormat("%.1f"))
    // Вниз луч расходится до этого угла, вверх - до половины его
    CONFIG_FIELD(float, height, {}, ::config::Meta{}.WithMin(1.0).WithMax(60.0).WithLabel("Высота, градусы").WithTooltip("Расхождение луча от оси: вниз - до этого угла (больше - пятно на дороге начинается ближе к машине), вверх - до половины. У ближнего со срезом верх задаёт срез").WithFormat("%.1f"))
    // Наклон оси вниз от направления фары в техданных
    CONFIG_FIELD(float, tilt, {}, ::config::Meta{}.WithMin(-10.0).WithMax(20.0).WithLabel("Наклон вниз, градусы").WithTooltip("Наклон всего луча вниз от направления фары: луч и пятно на дороге наклоняются вместе").WithFormat("%.2f").WithSliderMin(-5.0).WithSliderMax(10.0))
    // Ближе этого расстояния от точки фары вдоль оси луч не светит, за ним
    // набирает силу на коротком участке kBeamStartFadeScale
    CONFIG_FIELD(float, start, {}, ::config::Meta{}.WithMin(0.0).WithMax(500.0).WithLabel("Начало света, м").WithTooltip("Расстояние от точки фары вдоль оси луча, ближе которого свет не действует; за ним луч плавно набирает силу на коротком участке (около 1 м при 2 м, 2 м при 8 м). 0 - светит от самой фары; пока нет теней, ближняя часть луча выжигает свой капот и бампер").WithFormat("%.1f").WithSliderMax(30.0))
};

struct LowBeamSettings : config::Section<LowBeamSettings, config::Scope::Dev, BeamSettings> {
    // Срез верха: граница на cutHeight над осью (минус - под осью)
    CONFIG_FIELD(bool, cutTop, {}, ::config::Meta{}.WithLabel("Срез верха").WithTooltip("Резкая верхняя граница ближнего света: не слепит встречных. Выключено - верх луча мягкий, как у дальнего"))
    CONFIG_FIELD(float, cutHeight, {}, ::config::Meta{}.WithMin(-10.0).WithMax(10.0).WithLabel("Высота среза, градусы").WithTooltip("Угол верхней границы над осью луча; минус - под осью").WithFormat("%.2f").WithSliderMin(-5.0).WithSliderMax(5.0))
    // Справа от оси срез поднят ступенькой: обочина и знаки
    CONFIG_FIELD(bool, rightStep, {}, ::config::Meta{}.WithLabel("Ступенька справа").WithTooltip("Справа от оси срез поднят на 1.5 градуса: свет на обочину и знаки, встречных слева не слепит"))
};

// Стоп-сигнал или задний ход: широкий конус назад от фонаря
struct TailLightSettings : config::Section<TailLightSettings> {
    CONFIG_FIELD(float, brightness, {}, ::config::Meta{}.WithMin(0.0).WithMax(100.0).WithLabel("Яркость").WithTooltip("Сила фонаря: у самого фонаря освещённость равна яркости, вдвое меньше - на четверти дальности").WithUi(config::Ui::Log).WithFormat("%.2f").WithSliderMin(0.01).WithSliderMax(20.0))
    CONFIG_FIELD(LightColor, color, {}, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Цвет").WithTooltip("Цвет света в линейном пространстве; яркость задаётся отдельно").WithUi(config::Ui::Color))
    CONFIG_FIELD(float, range, {}, ::config::Meta{}.WithMin(0.5).WithMax(100.0).WithLabel("Дальность, м").WithTooltip("Дальше фонарь не светит, к этому расстоянию свет плавно гаснет. Светит широким конусом назад").WithFormat("%.1f").WithSliderMin(1.0).WithSliderMax(30.0))
};

// Сдвиг точки, из которой выходит свет, от точки огня в техданных в осях машины,
// м. along - от машины: у фар вперёд, у задних фонарей назад; outward - от
// середины машины в сторону огня, у левого и правого огня зеркально
struct LightPointOffset : config::Section<LightPointOffset> {
    CONFIG_FIELD(float, along, {}, ::config::Meta{}.WithMin(-2.0).WithMax(2.0).WithLabel("От машины, м").WithTooltip("Сдвиг точки выхода света от машины по её оси: у фар вперёд, у задних фонарей назад; минус - к середине машины").WithFormat("%.2f").WithSliderMin(-1.0).WithSliderMax(1.0))
    CONFIG_FIELD(float, up, {}, ::config::Meta{}.WithMin(-2.0).WithMax(2.0).WithLabel("Вверх, м").WithTooltip("Сдвиг точки выхода света вверх по оси машины; минус - вниз").WithFormat("%.2f").WithSliderMin(-1.0).WithSliderMax(1.0))
    CONFIG_FIELD(float, outward, {}, ::config::Meta{}.WithMin(-2.0).WithMax(2.0).WithLabel("Наружу, м").WithTooltip("Сдвиг в сторону от середины машины: левый огонь - влево, правый - вправо (зеркально); минус - к середине").WithFormat("%.2f").WithSliderMin(-1.0).WithSliderMax(1.0))
};

// Доля дальности, на которой середина луча падает на ровную дорогу
inline constexpr float kBeamAimShare = 0.375f;
// Высота фары над дорогой, по которой середина луча наводится на дорогу, м
inline constexpr float kBeamAimHeight = 0.9f;
// Начало света по умолчанию: без теней ближняя часть луча выжигает свой капот и бампер
inline constexpr float kBeamDefaultStart = 0.5f;
// Участок нарастания за началом света s: sqrt(s * kBeamStartFadeScale) м.
// Значение повторено в DeferredLighting.slang
inline constexpr float kBeamStartFadeScale = 0.5f;
// Затухание луча 1 / (a0 + a2 d^2): a0 ограничивает силу у самой фары
inline constexpr float kBeamAttenuation0 = 1.0f;
inline constexpr float kBeamAttenuation2 = 1.0f;

// Параметры огней машин отложенного освещения (render.headlightCones): файл
// config/dev/headlights.json; пишет отладочная панель
struct HeadlightSettings : config::Section<HeadlightSettings> {
    CONFIG_FIELD(LowBeamSettings, lowBeam, DefaultLowBeam(), ::config::Meta{}.WithLabel("Ближний свет"))
    CONFIG_FIELD(BeamSettings, highBeam, DefaultHighBeam(), ::config::Meta{}.WithLabel("Дальний свет"))
    CONFIG_FIELD(TailLightSettings, stop, DefaultStop(), ::config::Meta{}.WithLabel("Стоп-сигналы"))
    CONFIG_FIELD(TailLightSettings, reverse, DefaultReverse(), ::config::Meta{}.WithLabel("Задний ход"))
    // Точки выхода света: фары ближнего и дальнего, стоп-сигналы и задний ход
    CONFIG_FIELD(LightPointOffset, headlightPoint, {}, ::config::Meta{}.WithLabel("Точка фары"))
    CONFIG_FIELD(LightPointOffset, tailLightPoint, {}, ::config::Meta{}.WithLabel("Точка задних фонарей"))
    // Множитель силы всех огней машин
    CONFIG_FIELD(float, gain, 1.0f, ::config::Meta{}.WithMin(0.0).WithMax(10.0).WithLabel("Множитель яркости").WithTooltip("Множитель всех огней машин").WithFormat("%.2f"))
    // Огни машин дальше этого расстояния от камеры не подаются, м
    CONFIG_FIELD(float, maxDistance, 300.0f, ::config::Meta{}.WithMin(10.0).WithMax(2000.0).WithLabel("Дальность отбора машин, м").WithTooltip("Огни машин дальше этого расстояния от камеры не подаются").WithFormat("%.0f").WithSliderMax(1000.0))

    static LowBeamSettings DefaultLowBeam();
    static BeamSettings DefaultHighBeam();
    static TailLightSettings DefaultStop();
    static TailLightSettings DefaultReverse();

    void Sanitize();
    BeamShape Shape(bool high) const;
};

extern HeadlightSettings gHeadlightSettings;
