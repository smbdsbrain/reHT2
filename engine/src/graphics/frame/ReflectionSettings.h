#pragma once
#include "core/config/Section.h"
#include "graphics/frame/ReflectionUserSettings.h"

// Пределы полей отражений: общие для набора качества и общих полей
struct ReflectionLimits {
    static constexpr uint32 kMinProbeSize     = 32;
    static constexpr uint32 kMaxProbeSize     = 512;
    static constexpr float kMaxProbeFaces     = 6.0f;
    static constexpr float kMinProbeFar       = 20.0f;
    static constexpr float kMaxProbeFar       = 5000.0f;
    static constexpr float kMinProxySize      = 5.0f;
    static constexpr float kMaxProxySize      = 500.0f;
    static constexpr float kMinProxyHeight    = 1.0f;
    static constexpr float kMaxProxyHeight    = 500.0f;
    static constexpr float kMaxFarStart       = 2000.0f;
    static constexpr float kMaxF0             = 1.0f;
    static constexpr float kMaxWetGain        = 4.0f;
    static constexpr float kMinWetPower       = 2.0f;
    static constexpr float kMaxWetPower       = 4096.0f;
    static constexpr float kMaxWetSpecGain    = 20.0f;
    static constexpr int32 kMaxProbeDetail    = 100;
    static constexpr uint32 kMinFilterSamples = 1;
    static constexpr uint32 kMaxFilterSamples = 128;
    static constexpr float kMaxWaterBump      = 64.0f;
    // Наибольшее число шагов SSR совпадает с пределом цикла шейдера kSsrMaxSteps
    static constexpr uint32 kMinSsrSteps      = 4;
    static constexpr uint32 kMaxSsrSteps      = 64;
    static constexpr float kMinSsrThickness   = 0.05f;
    static constexpr float kMaxSsrThickness   = 20.0f;
    static constexpr float kMinSsrMaxDistance = 5.0f;
    static constexpr float kMaxSsrMaxDistance = 1000.0f;
    static constexpr float kMaxSsrEdge        = 0.5f;
    static constexpr float kMaxSsrBlur        = 4.0f;
    static constexpr float kMinSsrBlurMax     = 1.0f;
    static constexpr float kMaxSsrBlurMax     = 256.0f;
    static constexpr float kMinPuddleScale    = 0.5f;
    static constexpr float kMaxPuddleScale    = 100.0f;
    static constexpr float kMaxWetStretch     = 16.0f;
    static constexpr float kMaxPuddleRipple   = 4.0f;
    static constexpr float kMinPuddleDry      = 1.0f;
    static constexpr float kMaxPuddleDry      = 3600.0f;
    static constexpr float kMaxProbeLightGain = 10000.0f;
    static constexpr float kMinProbeLightSize = 0.05f;
    static constexpr float kMaxProbeLightSize = 5.0f;
    static constexpr uint32 kMaxProbeLightMax = 64;
};

// Значения отражений, которые задаёт уровень качества игрока
struct ReflectionPreset : ReflectionLimits, config::Section<ReflectionPreset> {
    // Сторона грани куба, степень двойки
    CONFIG_FIELD(uint32, probeSize, 128, ::config::Meta{}.WithMin(kMinProbeSize).WithMax(kMaxProbeSize).WithLabel("Сторона куба").WithTooltip("Сторона грани куба HDR в пикселях; смена - куб заново"))
    // Граней за кадр: дробное - грань раз в несколько кадров
    CONFIG_FIELD(float, probeFaces, 1.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxProbeFaces).WithLabel("Граней за кадр").WithTooltip("1 - куб за 6 кадров, 0.5 - грань раз в 2 кадра, 6 - весь куб каждый кадр; на ходу граней больше, чтобы куб не отставал от точки съёмки дальше 15 м").WithFormat("%.2f"))
    // Дальняя плоскость граней, м (не дальше дальней плоскости главного вида)
    CONFIG_FIELD(float, probeFar, 300.0f, ::config::Meta{}.WithMin(kMinProbeFar).WithMax(kMaxProbeFar).WithLabel("Дальность, м").WithTooltip("Дальняя плоскость граней (не дальше дальней плоскости главного вида)").WithFormat("%.0f").WithSliderMax(1000.0))
    // Детализация граней в процентах детализации главного вида
    CONFIG_FIELD(int32, probeDetail, 50, ::config::Meta{}.WithMin(0).WithMax(kMaxProbeDetail).WithLabel("Детализация, %").WithTooltip("Детализация граней в процентах детализации главного вида"))
    CONFIG_FIELD(bool, probeGrass, {}, ::config::Meta{}.WithLabel("Трава").WithTooltip("Трава в гранях куба"))
    CONFIG_FIELD(bool, probeTrees, true, ::config::Meta{}.WithLabel("Деревья").WithTooltip("Деревья в гранях куба"))
    // Уровни куба чтения: свёртка с лепестком GGX шероховатости уровня, выборок на
    // тексель; без префильтра - копии уровней куба граней (усреднение 2x2)
    CONFIG_FIELD(bool, prefilter, false, ::config::Meta{}.WithLabel("Префильтр").WithTooltip("Уровни куба - свёртка с лепестком GGX шероховатости уровня (матовое размыто ровно, без кубиков, но хвост лепестка на маленьком кубе выцветает отражение дымкой); выключено - уровни усреднением 2x2; действует со следующего обмена кубов"))
    CONFIG_FIELD(uint32, filterSamples, 32, ::config::Meta{}.WithMin(kMinFilterSamples).WithMax(kMaxFilterSamples).WithLabel("Выборок").WithTooltip("Выборок на тексель префильтра; мало - пятна на матовом, много - дороже обмен кубов (время - filter в строке env)").WithUi(config::Ui::Log).WithWidth(8.0f))
    CONFIG_FIELD(uint32, ssrSteps, 24, ::config::Meta{}.WithMin(kMinSsrSteps).WithMax(kMaxSsrSteps).WithLabel("Шагов луча").WithTooltip("Шагов по экрану до уточнения; мало - тонкие предметы (столбы) пропадают из отражения"))
    CONFIG_FIELD(float, ssrMaxDistance, 300.0f, ::config::Meta{}.WithMin(kMinSsrMaxDistance).WithMax(kMaxSsrMaxDistance).WithLabel("Дальность луча, м").WithTooltip("Длина луча; к концу SSR гаснет в куб").WithFormat("%.0f").WithSliderMax(300.0))
    CONFIG_FIELD(bool, ssrWater, true, ::config::Meta{}.WithLabel("На воде").WithTooltip("SSR на воде по нормали с волнами (реки и озёра G-прохода - по кадру прошлого кадра)"))
    CONFIG_FIELD(bool, ssrHalfRes, {}, ::config::Meta{}.WithLabel("Половинное разрешение").WithTooltip("Резкий проход SSR шероховатого (влажный асфальт) вдвое меньше по сторонам - вчетверо меньше лучей; почти зеркало трассируется в полном"))
    CONFIG_FIELD(float, ssrBlurMax, 48.0f, ::config::Meta{}.WithMin(kMinSsrBlurMax).WithMax(kMaxSsrBlurMax).WithLabel("Предел размытия, пикс").WithTooltip("Наибольшее отклонение размытия SSR шероховатого в пикселях кадра; где нужно больше вдвое и сильнее, SSR уступает кубу").WithFormat("%.0f").WithSliderMax(128.0))
    CONFIG_FIELD(bool, probeLights, true, ::config::Meta{}.WithLabel("Огни в кубе").WithTooltip("Фонари и светофоры (свечения), лампы и огни машин, найденные гранями куба, - ночью их отражают мокрый асфальт, лужи, вода и краска тем же лепестком, что и куб (в самом кубе огней нет); действует с ближайшего круга граней"))
    CONFIG_FIELD(bool, probeLamps, true, ::config::Meta{}.WithLabel("Лампы").WithTooltip("И лампы главного вида и граней (кроме скрытых, ламп неба и трюковых ламп фар; рядом со свечением - один огонь); выключено - только свечения и машины"))
    CONFIG_FIELD(uint32, probeLightMax, 32, ::config::Meta{}.WithMin(0).WithMax(kMaxProbeLightMax).WithLabel("Огней на грань").WithTooltip("Самых ярких (яркость на телесный угол тела) огней с грани, всего не больше 32; 0 - без огней"))

    // Значения вне пределов - в пределы, нечисловые - умолчание поля
    void Sanitize();
};

// Параметры отражений окружения отложенного освещения: файл config/dev/reflections.json;
// на лету - раздел "Отражения" отладочной панели. Включение, уровень качества и SSR -
// выбор игрока (ReflectionUserSettings). Одна проба у машины игрока или камеры: куб, грани которого по кругу
// рисуются видами без побочных эффектов, проход "Отражения" после света и тумана;
// поверх куба - отражение по экрану (SSR) из копии цели света
struct ReflectionSettings : ReflectionLimits, config::Section<ReflectionSettings> {
    using Quality = ReflectionUserSettings::Quality;

    // Обход грани: от комнаты точки съёмки по порталам или все комнаты загруженных
    // модулей, пересекающие пирамиду грани
    enum class Traverse : uint8 {
        Portals,
        Rooms,
    };

    // Посредник параллакса (rhi::EnvProxyMode): Depth - точка, где луч уходит за
    // поверхность, видимую из точки съёмки (расстояние до неё - в альфе куба)
    enum class Proxy : uint8 {
        Off,
        Box,
        Sphere,
        Depth,
        Count,
    };

    static constexpr const char* kTraverseNames[] = {"portals", "rooms"};
    static constexpr const char* kProxyNames[]    = {"off", "box", "sphere", "depth"};

    // Наборы уровней качества; действует набор уровня игрока gReflectionUserSettings.quality
    CONFIG_FIELD(ReflectionPreset, low, ([] { ReflectionPreset v {}; v.probeSize = 128; v.probeFaces = 6.0f; v.probeFar = 45.0f; v.filterSamples = 16; v.ssrSteps = 12; v.ssrWater = false; v.ssrHalfRes = true; v.probeLights = false; v.probeLightMax = 16; return v; }()), ::config::Meta{}.WithLabel("Низкое").WithTooltip("Набор уровня low"))
    CONFIG_FIELD(ReflectionPreset, medium, ([] { ReflectionPreset v {}; v.probeFaces = 2.0f; v.probeFar = 69.0f; v.filterSamples = 16; v.ssrSteps = 16; v.ssrWater = false; v.ssrHalfRes = true; v.probeLightMax = 16; return v; }()), ::config::Meta{}.WithLabel("Среднее").WithTooltip("Набор уровня medium"))
    CONFIG_FIELD(ReflectionPreset, high, ([] { ReflectionPreset v {}; v.probeFaces = 6.0f; v.probeFar = 155.0f; return v; }()), ::config::Meta{}.WithLabel("Высокое").WithTooltip("Набор уровня high"))
    CONFIG_FIELD(ReflectionPreset, ultra, ([] { ReflectionPreset v {}; v.probeSize = 256; v.probeFaces = 6.0f; v.probeFar = 155.0f; v.filterSamples = 64; v.ssrSteps = 40; v.probeLightMax = 64; return v; }()), ::config::Meta{}.WithLabel("Ультра").WithTooltip("Набор уровня ultra"))
    CONFIG_FIELD(Traverse, traverse, Traverse::Portals, ::config::Meta{}.WithLabel("Обход граней").WithTooltip("rooms - все комнаты загруженных модулей в пирамиде грани, как у теней; portals - от комнаты точки съёмки по порталам, как главный вид").WithNames(kTraverseNames))
    CONFIG_FIELD(bool, probeSea, true, ::config::Meta{}.WithLabel("Море").WithTooltip("Море в гранях куба"))
    // Точка съёмки - центр кузова машины игрока, пока камера не дальше probePlayerRange;
    // иначе камера
    CONFIG_FIELD(bool, probeOnPlayer, true, ::config::Meta{}.WithLabel("Проба у машины игрока").WithTooltip("Куб снимается из центра кузова машины игрока: её краска и дорога вокруг отражают окружение из своей точки. Камера дальше дальности - из камеры. Выключено - всегда из камеры"))
    CONFIG_FIELD(float, probePlayerRange, 60.0f, ::config::Meta{}.WithMin(0.0).WithMax(1000.0).WithLabel("Дальность до машины, м").WithTooltip("Камера дальше этого от машины игрока (ТВ-камера, облёт) - куб снимается из камеры").WithFormat("%.0f").WithSliderMax(300.0))
    CONFIG_FIELD(bool, probeSelf, {}, ::config::Meta{}.WithLabel("Своя машина").WithTooltip("Машина игрока в гранях куба; без неё отражение не показывает её саму на капоте и на дороге перед ней"))
    CONFIG_FIELD(Proxy, proxy, Proxy::Depth, ::config::Meta{}.WithLabel("Посредник параллакса").WithTooltip("Куб выбирается по точке, где отражённый луч выходит из бокса или сферы вокруг точки съёмки (depth - где он уходит за поверхность, видимую из точки съёмки: расстояние до неё в альфе куба); действует со следующего круга граней").WithNames(kProxyNames))
    // Полуширина бокса по горизонтали (радиус сферы) и высота его верха над землёй, м
    CONFIG_FIELD(float, proxySize, 40.0f, ::config::Meta{}.WithMin(kMinProxySize).WithMax(kMaxProxySize).WithLabel("Полуразмер, м").WithTooltip("Полуширина бокса по горизонтали или радиус сферы; коррекция бокса плавно гаснет от трети полуразмера к краю").WithFormat("%.0f").WithSliderMax(200.0))
    CONFIG_FIELD(float, proxyHeight, 60.0f, ::config::Meta{}.WithMin(kMinProxyHeight).WithMax(kMaxProxyHeight).WithLabel("Высота бокса, м").WithTooltip("Верх бокса над землёй под точкой съёмки").WithFormat("%.0f").WithSliderMax(200.0))
    // Начало дальнего слоя, м: промах SSR и коррекции по глубине куба (посредник
    // depth) берёт дальний куб - тот же снимок без того, что ближе (дыры заполнены
    // окружающей далью); 0 - дальнего куба нет, промах берёт куб по самому лучу
    CONFIG_FIELD(float, farStart, 100.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxFarStart).WithLabel("Начало дальнего слоя, м").WithTooltip("Где отражение по экрану и коррекция по глубине куба ничего не нашли, куб берётся дальний - тот же снимок без того, что ближе (дыры заполнены окружающей далью), по сфере вдвое большего радиуса: ближний предмет не встаёт в отражение второй копией; 0 - выключено, промах берёт куб по самому лучу. Только при посреднике \"Глубина куба\"; действует со следующего круга граней").WithFormat("%.0f").WithSliderMax(400.0))
    // Краска машин (материалы с бликом): отражение лака по Френелю с F0 paintF0 и
    // шероховатостью GGX paintRoughness (блеск материала - только блик ламп)
    CONFIG_FIELD(float, paintF0, 0.04f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxF0).WithLabel("F0 краски").WithTooltip("Доля отражения при взгляде по нормали; к скользящему углу растёт, у шероховатой - заметно меньше 1").WithFormat("%.3f").WithSliderMax(0.25))
    CONFIG_FIELD(float, paintRoughness, 0.04f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Шероховатость лака").WithTooltip("Шероховатость GGX отражения краски - мип куба и размытие SSR; блик ламп по блеску материала не меняется").WithFormat("%.3f").WithSliderMax(0.5))
    // Мокрый асфальт: слой отражения окружения дороги заменяется кубом; вес - вес
    // слоя (0.2 при полном дожде) на wetGain, Френель с F0 wetF0, блик ламп
    // степени wetPower с силой "вес слоя * wetSpecGain"
    CONFIG_FIELD(bool, wet, true, ::config::Meta{}.WithLabel("Мокрая дорога").WithTooltip("Картинка отражения мокрой дороги заменяется кубом, лампы и фары дают блики; выключено - как без отражений"))
    CONFIG_FIELD(float, wetGain, 1.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxWetGain).WithLabel("Вес отражения").WithTooltip("Вес при полном дожде (слой 0.2), дальше - пропорционально дождю").WithFormat("%.2f"))
    CONFIG_FIELD(float, wetF0, 0.03f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxF0).WithLabel("F0 мокрого").WithTooltip("Доля отражения при взгляде сверху").WithFormat("%.3f").WithSliderMax(0.25))
    CONFIG_FIELD(float, wetPower, 256.0f, ::config::Meta{}.WithMin(kMinWetPower).WithMax(kMaxWetPower).WithLabel("Степень блика").WithTooltip("Степень Блинна бликов ламп и размытие отражения без луж (больше - резче); при лужах размытие - шероховатость асфальта").WithUi(config::Ui::Log).WithFormat("%.0f").WithSliderMax(2048.0))
    CONFIG_FIELD(float, wetSpecGain, 4.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxWetSpecGain).WithLabel("Сила бликов").WithTooltip("Сила блика = вес слоя (0.2 при полном дожде) x это").WithFormat("%.2f"))
    // Вода (море, реки, озёра): слой окружения воды за bump-стадией заменяется кубом
    // по нормали воды, наклонённой смещением bump на waterBump; вес - альфа
    // текстуры слоя, доля waterFresnel его - Френель с F0 waterF0; размытие -
    // степень блика waterPower
    CONFIG_FIELD(bool, water, true, ::config::Meta{}.WithLabel("Вода отражает куб").WithTooltip("Картинка отражения моря, рек и озёр заменяется кубом по нормали воды с волнами bump; выключено - как без отражений"))
    CONFIG_FIELD(float, waterBump, 0.4f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxWaterBump).WithLabel("Волны").WithTooltip("Наклон нормали воды на единицу смещения bump-стадии; 0 - зеркальная гладь").WithFormat("%.1f").WithSliderMax(32.0))
    CONFIG_FIELD(float, waterFresnel, 0.5f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Доля Френеля").WithTooltip("Вес отражения = альфа слоя из данных x (1 - доля + доля x Френель); 0 - вес как в данных, 1 - сверху вода почти не отражает").WithFormat("%.2f"))
    CONFIG_FIELD(float, waterF0, 0.02f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxF0).WithLabel("F0 воды").WithTooltip("Доля отражения при взгляде сверху").WithFormat("%.3f").WithSliderMax(0.25))
    CONFIG_FIELD(float, waterPower, 2048.0f, ::config::Meta{}.WithMin(kMinWetPower).WithMax(kMaxWetPower).WithLabel("Чёткость воды").WithTooltip("Степень Блинна, задающая размытие отражения (больше - резче)").WithUi(config::Ui::Log).WithFormat("%.0f").WithSliderMax(2048.0))
    // Отражение по экрану поверх куба: мокрое, краска (ssrPaint) и вода (ssrWater).
    // Луч - ssrSteps шагов по экрану в пределах ssrMaxDistance м, попадание - за
    // поверхностью не глубже ssrThickness м (плюс шаг); шероховатость GGX выше
    // ssrRoughness - только куб; у края вьюпорта (доля ssrEdge) SSR гаснет;
    // ssrBlur - множитель размытия (конус лепестка). У шероховатых (мокрое вне луж)
    // резкий проход идёт отдельной целью (ssrHalfRes - вдвое меньшей) и размывается
    // целиком, с уверенностью; отклонение размытия не больше ssrBlurMax пикселей
    CONFIG_FIELD(float, ssrThickness, 1.0f, ::config::Meta{}.WithMin(kMinSsrThickness).WithMax(kMaxSsrThickness).WithLabel("Толщина, м").WithTooltip("Насколько луч может уйти за поверхность и считаться попавшим (плюс длина шага); много - тянутся тени за предметами, мало - дыры").WithFormat("%.2f").WithSliderMax(5.0))
    CONFIG_FIELD(float, ssrRoughness, 0.35f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Порог шероховатости").WithTooltip("Шероховатость GGX, выше которой только куб (лак машин - paintRoughness, мокрое и вода - по степени блика, влажный асфальт при лужах - wetRoughness)").WithFormat("%.2f"))
    CONFIG_FIELD(float, ssrEdge, 0.1f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxSsrEdge).WithLabel("Угасание у края").WithTooltip("Доля вьюпорта у края, на которой SSR гаснет в куб").WithFormat("%.2f"))
    CONFIG_FIELD(float, ssrBlur, 0.13f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxSsrBlur).WithLabel("Размытие").WithTooltip("Множитель размытия SSR конусом лепестка шероховатости на пути луча; у шероховатого размывается всё отражение вместе с краем силуэта, у почти зеркала (лужа, лак) - только цвет; 0 - резко").WithFormat("%.2f"))
    // На выпуклом кузове SSR на скользящих углах берёт соседние предметы кадра: тонкие светлые полосы
    CONFIG_FIELD(bool, ssrPaint, false, ::config::Meta{}.WithLabel("На краске").WithTooltip("SSR и на машинах (мокрая дорога - всегда при SSR). Выключено - краска отражает только куб"))
    // Лужи на мокром (только при wet): маска процедурным шумом в мировых
    // координатах, пятна puddleScale м, доля площади puddleAmount при полной
    // мокрости (её ведёт погода, высыхание - puddleDry с игрового времени). Середина
    // лужи - почти зеркало, темнее асфальт под водой (альбедо x puddleDarken), рябь
    // от капель силы puddleRipple; влажный асфальт вне луж - шероховатость
    // wetRoughness, отражение вытянуто по вертикали экрана в wetStretch раз
    CONFIG_FIELD(bool, puddles, true, ::config::Meta{}.WithLabel("Лужи на мокром").WithTooltip("Пятна луж на мокрой дороге (маска по мировым координатам), середина - зеркало, вне луж влажный асфальт с вытянутым отражением; выключено - мокрое как без луж"))
    CONFIG_FIELD(float, puddleAmount, 0.7f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Доля площади").WithTooltip("Доля мокрой дороги под лужами при полной мокрости").WithFormat("%.2f"))
    CONFIG_FIELD(float, puddleScale, 6.0f, ::config::Meta{}.WithMin(kMinPuddleScale).WithMax(kMaxPuddleScale).WithLabel("Размер пятен, м").WithTooltip("Размер крупных пятен шума маски").WithUi(config::Ui::Log).WithFormat("%.1f").WithSliderMax(30.0))
    CONFIG_FIELD(float, puddleDarken, 0.6f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Затемнение").WithTooltip("На сколько темнее асфальт под водой в середине лужи").WithFormat("%.2f"))
    CONFIG_FIELD(float, puddleRipple, 1.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxPuddleRipple).WithLabel("Рябь").WithTooltip("Сила ряби от капель в лужах при дожде; 0 - без ряби").WithFormat("%.2f").WithSliderMax(2.0))
    CONFIG_FIELD(float, puddleDry, 240.0f, ::config::Meta{}.WithMin(kMinPuddleDry).WithMax(kMaxPuddleDry).WithLabel("Высыхание, с").WithTooltip("За сколько секунд игрового времени высыхают лужи от полной мокрости").WithFormat("%.0f").WithSliderMax(900.0))
    CONFIG_FIELD(float, wetRoughness, 0.25f, ::config::Meta{}.WithMin(0.0).WithMax(1.0).WithLabel("Шероховатость асфальта").WithTooltip("Шероховатость GGX отражения влажного асфальта вне луж (при лужах)").WithFormat("%.2f").WithSliderMax(0.5))
    CONFIG_FIELD(float, wetStretch, 3.0f, ::config::Meta{}.WithMin(1.0).WithMax(kMaxWetStretch).WithLabel("Вытягивание").WithTooltip("Отношение длины лепестка отражения влажного асфальта по вертикали экрана к ширине (площадь та же: поперёк шероховатость / корень, вдоль - x корень); 1 - круглый").WithFormat("%.1f").WithSliderMax(8.0))
    // Огни куба: свечения фонарей и светофоров ($$DynamicGlow), лампы (probeLamps)
    // и огни машин, найденные гранями, отражаются мокрым, краской и водой -
    // светящееся тело радиуса probeLightSize м с яркостью probeLightGain (у ламп -
    // с долей по цвету, у направленных огней - по направлению на точку съёмки); с
    // грани не больше probeLightMax самых ярких, всего - rhi::kEnvMaxReflectLights
    CONFIG_FIELD(float, probeLightGain, 5.0f, ::config::Meta{}.WithMin(0.0).WithMax(kMaxProbeLightGain).WithLabel("Яркость огней").WithTooltip("Яркость светящегося тела (1 - белое); в луже и на лаке огонь - пятно этой яркости, на шероховатом асфальте та же энергия расплывается по лепестку и тусклее").WithUi(config::Ui::Log).WithFormat("%.0f").WithSliderMin(1.0).WithSliderMax(2000.0))
    CONFIG_FIELD(float, probeLightSize, 0.3f, ::config::Meta{}.WithMin(kMinProbeLightSize).WithMax(kMaxProbeLightSize).WithLabel("Размер огня, м").WithTooltip("Радиус светящегося тела огня").WithFormat("%.2f").WithSliderMax(2.0))
    // Отладка: куб не обновляется
    bool frozen {};
    // Отладка: вода - только куб, вес слоя 1
    bool waterOnly {};
    // Отладка: отражение только по экрану, без куба
    bool ssrOnly {};
    // Отладка: мокрость луж (и сила ряби) puddleForceWetness вместо погоды
    bool puddleForce {};
    float puddleForceWetness {1.0f};

    // Мокрый асфальт в G-буфере - при включённых отражениях
    static bool Enabled() { return gReflectionUserSettings.enabled; }
    bool WetActive() const { return Enabled() && wet; }
    bool WaterActive() const { return Enabled() && water; }
    static bool SsrActive() { return Enabled() && gReflectionUserSettings.ssr; }
    bool PuddlesActive() const { return WetActive() && puddles; }
    bool ProbeLightsActive() const { return Enabled() && Active().probeLights && Active().probeLightMax > 0; }

    ReflectionPreset& Preset(Quality quality);
    const ReflectionPreset& Preset(Quality quality) const;
    // Набор уровня игрока
    const ReflectionPreset& Active() const { return Preset(gReflectionUserSettings.quality); }
    static const char* ProxyName(Proxy proxy);
    static const char* TraverseName(Traverse traverse);

    void Sanitize();
};

inline ReflectionSettings gReflectionSettings;
