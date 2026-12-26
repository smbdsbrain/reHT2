#pragma once
#include "core/config/Section.h"
#include "graphics/rhi/RhiTypes.h"
#include "math/Rect.h"
#include "platform/Window.h"

// Вывод из окна выбора при старте: группа graphics.display файла config/settings.json
struct DisplaySettings : config::Section<DisplaySettings, config::Scope::User> {
    // Что задаёт размер кадра заезда
    using FrameSize = platform::DisplayFrameSize;
    // На GLES, а значит на Android и iOS, освещение всегда forward
    enum class Lighting : uint8 {
        Forward,
        Deferred,
    };

    static constexpr const char* kFrameSizeNames[] = {"monitor", "custom", "menu"};
    static constexpr const char* kLightingNames[]  = {"forward", "deferred"};

    CONFIG_FIELD(int32, monitor, -1, ::config::Meta{}.WithMin(-1).WithMax(64).WithLabel("Монитор").WithTooltip("Номер монитора в порядке перечисления; -1 и номер вне списка - основной"))
    CONFIG_FIELD(FrameSize, frameSize, FrameSize::Monitor, ::config::Meta{}.WithLabel("Размер кадра").WithTooltip("Размер кадра заезда: monitor - размер монитора, custom - width x height, menu - размер ступени [EFFECTS] video из truck.ini. На Android и iOS - всегда размер экрана").WithNames(kFrameSizeNames))
    CONFIG_FIELD(int32, width, {}, ::config::Meta{}.WithMin(0).WithMax(16384).WithLabel("Ширина кадра").WithTooltip("Ширина кадра при frameSize = custom; меньше 640 - размер монитора"))
    CONFIG_FIELD(int32, height, {}, ::config::Meta{}.WithMin(0).WithMax(16384).WithLabel("Высота кадра").WithTooltip("Высота кадра при frameSize = custom; меньше 480 - размер монитора"))
    CONFIG_FIELD(bool, windowed, {}, ::config::Meta{}.WithLabel("В окне").WithTooltip("Оконный режим; на Android и iOS - всегда полный экран"))
    CONFIG_FIELD(bool, vsync, true, ::config::Meta{}.WithLabel("Вертикальная синхронизация"))
    CONFIG_FIELD(bool, showDialog, true, ::config::Meta{}.WithLabel("Окно выбора при старте").WithTooltip("Выключено - окно открывают Shift при запуске или ключ командной строки -display"))
    CONFIG_FIELD(bool, noLod, true, ::config::Meta{}.WithLabel("Без LOD").WithTooltip("Модели рисуются самым детальным уровнем; фонари, колёса и другие детали, которые оригинал убирает вдали, остаются на любом расстоянии (в тенях и отражениях окружения их нет); отсечение по области остаётся"))

    // Бэкенд рендера этого запуска: render.renderApi под платформу
    rhi::Backend activeRenderApi = rhi::Backend::D3D11;
    // Режим освещения этого запуска
    Lighting activeLighting = Lighting::Forward;
    // Монитор этого запуска: monitor или основной, если monitor не выбран или отключён
    int32 activeMonitor = 0;
    // Выбранный монитор в координатах рабочего стола
    Rect monitorRect;
};

extern DisplaySettings& gDisplaySettings;

// Монитор по номеру, размер кадра и бэкенд под платформу, режим освещения запуска
void ResolveDisplaySettings();

// Уровни теней и отражений deferred окон настроек: 0 - выключено, 1-4 - наборы
// low, medium, high, ultra; новый уровень отражений ставит SSR по умолчанию для него
int32 GetShadowLevel();
int32 GetReflectionLevel();
void ApplyShadowLevel(int32 level);
void ApplyReflectionLevel(int32 level);

// Окно выбора монитора и разрешения; показывается, если не отключено, и всегда
// при зажатом Shift или ключе -display в commandLine. Выбор сохраняется в
// config/settings.json. false - игрок выбрал выход
bool RunDisplayDialog(const char* commandLine);
