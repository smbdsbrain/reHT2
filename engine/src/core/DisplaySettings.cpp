#include "core/DisplaySettings.h"
#include "core/Headless.h"

#include "core/UserSettings.h"
#include "graphics/RenderSettings.h"

#include <SDL3/SDL_platform.h>
#include <algorithm>
#include <cmath>
#include <vector>
#include <type_traits>
#include <utility>


namespace {

constexpr int32 kQualityLevels = 4;

template <class User>
int32 QualityLevel(const User& user) {
    return user.enabled ? static_cast<int32>(user.quality) + 1 : 0;
}

// SSR отражений при смене уровня - по уровню
template<class T, class Q, class = void> struct HasApplyQuality : std::false_type {};
template<class T, class Q> struct HasApplyQuality<T, Q, std::void_t<decltype(std::declval<T&>().ApplyQuality(std::declval<Q>()))>> : std::true_type {};

template <class User>
void ApplyQualityLevel(User& user, int32 level) {
    user.enabled = level > 0;
    if (level > 0 && level <= kQualityLevels) {
        const auto quality = static_cast<typename User::Quality>(level - 1);
        if (quality != user.quality) {
            if constexpr (HasApplyQuality<User, decltype(quality)>::value) {
                user.ApplyQuality(quality);
            } else {
                user.quality = quality;
            }
        }
    }
}

} // namespace

void ResolveDisplaySettings() {
    if (gHeadless.active()) {
        gDisplaySettings.frameSize = DisplaySettings::FrameSize::Custom;
        gDisplaySettings.width = 800;
        gDisplaySettings.height = 600;
        gDisplaySettings.windowed = true;
    }
    DisplaySettings& s                                = gDisplaySettings;
    const std::vector<platform::MonitorInfo> monitors = platform::EnumerateMonitors();
    s.activeMonitor                                   = s.monitor;
    if (s.monitor < 0 || static_cast<size_t>(s.monitor) >= monitors.size()) {
        s.activeMonitor = 0;
        for (size_t i = 0; i < monitors.size(); ++i) {
            if (monitors[i].primary) {
                s.activeMonitor = static_cast<int32>(i);
            }
        }
    }
    s.monitorRect = monitors.empty() ? platform::PrimaryScreenRect() : monitors[static_cast<size_t>(s.activeMonitor)].rect;
    if (s.frameSize != DisplaySettings::FrameSize::Custom || s.width < 640 || s.height < 480) {
        if (s.frameSize == DisplaySettings::FrameSize::Custom) {
            s.frameSize = DisplaySettings::FrameSize::Monitor;
        }
        s.width  = 0;
        s.height = 0;
    }

#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
    // Окно на телефоне всегда во весь экран
    s.frameSize = DisplaySettings::FrameSize::Monitor;
    s.width     = 0;
    s.height    = 0;
    s.windowed  = false;
#endif
#ifdef SDL_PLATFORM_IOS
    // Границы экрана UIKit - в точках, а кадр игры строится в пикселях экрана
    if (!monitors.empty()) {
        const platform::MonitorInfo& info = monitors[static_cast<size_t>(s.activeMonitor)];
        const float density               = platform::DisplayPixelDensity(info.displayId);
        s.frameSize                       = DisplaySettings::FrameSize::Custom;
        s.width                           = static_cast<int32>(std::lround(static_cast<float>(info.rect.Width()) * density));
        s.height                          = static_cast<int32>(std::lround(static_cast<float>(info.rect.Height()) * density));
    }
#endif

    s.activeRenderApi = gRenderSettings.renderApi;
#if defined(__ANDROID__) || defined(SDL_PLATFORM_IOS)
    // Настольного OpenGL на телефоне нет
    s.activeRenderApi = rhi::Backend::OpenGLES;
#elif !defined(_WIN32)
    if (s.activeRenderApi == rhi::Backend::D3D11) {
        s.activeRenderApi = rhi::Backend::OpenGL;
    }
#endif
    const bool deferred = gGraphicsQuality.lighting == DisplaySettings::Lighting::Deferred && s.activeRenderApi != rhi::Backend::OpenGLES;
    s.activeLighting    = deferred ? DisplaySettings::Lighting::Deferred : DisplaySettings::Lighting::Forward;
}

int32 GetShadowLevel() {
    return QualityLevel(gShadowUserSettings);
}

int32 GetReflectionLevel() {
    return QualityLevel(gReflectionUserSettings);
}

void ApplyShadowLevel(int32 level) {
    ApplyQualityLevel(gShadowUserSettings, level);
}

void ApplyReflectionLevel(int32 level) {
    ApplyQualityLevel(gReflectionUserSettings, level);
}
