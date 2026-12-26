#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace reht2::model {
struct ScreenMode {
    unsigned width,height,bits;
};
struct Display {
    // mode 0 keeps the widescreen size used by existing RHTI profiles.
    unsigned mode=0,mirrors=0,distance=1,effects=3,budget=0;
    static constexpr unsigned safe_mode=3,preview_ms=10000,tip_ms=650;
    static constexpr std::array<unsigned,7> budgets{0,2,4,8,16,32,64};
    bool valid() const noexcept {
        return mode<=4 && mirrors<=2 && distance<=3 && effects<=3 &&
            (budget==0 || (budget>=2 && budget<=4096));
    }
    bool extended() const noexcept {
        return mode || mirrors || distance!=1 || effects!=3 || budget;
    }
    ScreenMode size(bool lite) const noexcept {
        constexpr ScreenMode presets[]={{640,480,16},{800,600,16},{1024,768,16},{1600,1200,16}};
        if (mode>=1 && mode<=4) return presets[mode-1];
        return lite ? ScreenMode{640,360,32} : ScreenMode{1280,720,32};
    }
    float range() const noexcept {
        constexpr float metres[]={115,210,320,480};
        return metres[distance<=3 ? distance : 1];
    }
};

struct TexturePlan {
    unsigned mode,detail;
};
inline constexpr std::uint64_t mib=1048576;
// Memory figures are supplied by the adapter or by a reproducible test.
// The old quality scale has five positions, independent of RES filenames.
inline std::optional<TexturePlan> texture_plan(std::uint64_t video,std::uint64_t free,
                                                std::uint64_t ram,bool full) noexcept {
    if (video<2*mib) return {};
    if (video<4*mib) return TexturePlan{1,0};
    if (video<8*mib || !full) return TexturePlan{2,unsigned(free>=2*mib)};
    unsigned level=free<2*mib ? 0u : free<4*mib ? 1u : free<16*mib ? 2u : free<32*mib ? 3u : 4u;
    return TexturePlan{3,level>1 && ram<60*mib ? 1u : level};
}
} // namespace reht2::model
