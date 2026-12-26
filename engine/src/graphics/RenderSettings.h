#pragma once
#include "core/config/Section.h"
#include "graphics/rhi/RhiTypes.h"

#if defined(__ANDROID__) || defined(__APPLE__)
// Запись кадра на телефоне и Mac заметна (1-3 мс), поток рендера её прячет
inline constexpr uint32 kDefaultRenderThread = 1;
#else
inline constexpr uint32 kDefaultRenderThread = 0;
#endif

// Устройство, кадр и отложенное освещение: файл config/dev/render.json.
// Значения расходятся по глобалам подсистем в Apply - при загрузке, до создания устройства
struct RenderSettings : config::Section<RenderSettings> {
    static constexpr const char* kRenderApiNames[] = {"d3d11", "gl", "gles"};

    CONFIG_FIELD(rhi::Backend, renderApi, rhi::Backend::D3D11, ::config::Meta{}.WithLabel("Бэкенд").WithTooltip("Вне Windows d3d11 становится gl, на Android и iOS всегда gles").WithNames(kRenderApiNames))
    CONFIG_FIELD(uint32, thread, kDefaultRenderThread, ::config::Meta{}.WithMax(2).WithLabel("Поток рендера").WithTooltip("0 - прямые вызовы бэкенда, 1 - поток рендера, 2 - запись и проигрывание в том же потоке (отладка записи)"))
    CONFIG_FIELD(uint32, persistentBuffers, 1, ::config::Meta{}.WithMax(2).WithLabel("Постоянно отображённые буферы").WithTooltip("0 - выключены, 1 - включены на GLES, 2 - и на настольном OpenGL"))
    CONFIG_FIELD(uint32, commandLogFrames, {}, ::config::Meta{}.WithLabel("Кадров в журнале команд").WithTooltip("Число первых кадров, команды которых пишутся в render_commands.log (при thread не 0)"))
    CONFIG_FIELD(bool, dumpShaders, {}, ::config::Meta{}.WithLabel("Выгрузка шейдеров GL").WithTooltip("Собранные варианты программы сцены GL дописываются в shader_variants.txt (для tools/shader_check)"))
    CONFIG_FIELD(bool, rhiTest, {}, ::config::Meta{}.WithLabel("Самотест RHI").WithTooltip("Проверка возможностей RHI после создания устройства, итог - в king_debug.log"))
    CONFIG_FIELD(float, scale, 1.0f, ::config::Meta{}.WithMin(0.5).WithMax(1.0).WithLabel("Доля кадра").WithTooltip("Трёхмерные виды рисуются в цель этой доли кадра"))
    CONFIG_FIELD(bool, stats, {}, ::config::Meta{}.WithLabel("Статистика кадра"))
    CONFIG_FIELD(bool, debugView, {}, ::config::Meta{}.WithLabel("Вид из фар").WithTooltip("Вид из фар машины игрока в углу кадра"))
    CONFIG_FIELD(bool, globalLamps, true, ::config::Meta{}.WithLabel("Лампы светят всему виду").WithTooltip("Выключено - лампа поддерева светит только своему поддереву, как в forward"))
    CONFIG_FIELD(bool, offscreenLamps, true, ::config::Meta{}.WithLabel("Лампы вне обхода").WithTooltip("Подавать лампы, до блоков которых обход вида не дошёл; только при globalLamps"))
    CONFIG_FIELD(float, exposure, 1.0f, ::config::Meta{}.WithMin(0.05).WithMax(20.0).WithLabel("Экспозиция").WithTooltip("Множитель яркости перед tone mapping"))
    CONFIG_FIELD(float, glowGain, 2.0f, ::config::Meta{}.WithMin(0.0).WithMax(20.0).WithLabel("Усиление свечений").WithTooltip("Множитель яркости светящегося отложенного прозрачного"))
    CONFIG_FIELD(bool, headlightCones, true, ::config::Meta{}.WithLabel("Лучи фар").WithTooltip("Выключено - прожекторы фар модели, как в forward, без света стоп-сигналов и заднего хода"))

    void Apply() const;
};

inline RenderSettings gRenderSettings;
