#pragma once
#include <reht2/presentation/hud.hpp>
#include <reht2/model/font.hpp>
#include <reht2/model/scene.hpp>

namespace reht2::presentation {

// All bitmaps belong to the current data set. No archive offsets escape
// the loader. Coordinates below are logical pixels, with a top-left origin.
struct HudSkin {
    model::Material strip,message,offer,info,portrait;
    model::Material standings,company;
    model::BitmapFont matrix,icons;
    bool valid() const noexcept;
};

std::string freight_name(std::string_view key,bool english);
std::string town_name(std::string_view code,bool english);

struct RoadHudState {
    model::Hud panel;
    PanelUnits units{};
    bool manual=false,parked=false,show_info=false;
    std::string vehicle,cargo,target,message;
    struct Offer {
        std::array<std::string,7> values;
        std::string bay;
    };
    std::optional<Offer> offer;
    struct Register {
        bool staff=false;
        std::array<std::string,4> totals{};
        std::vector<std::array<std::string,5>> rows;
        std::string footer;
        unsigned active=10;
    };
    std::optional<Register> directory;
};

struct HudLayer {
    model::Material image;
    unsigned x=0,y=0;
    bool visible=false;
    std::uint64_t revision=0;
};

class RoadHud {
public:
    explicit RoadHud(HudSkin);
    // Keep an 800 x 600 reference area. Wide screens reveal the lateral
    // extensions in the 1600-pixel source without stretching the instruments.
    void update(const RoadHudState&,unsigned width,unsigned height);
    bool directory(bool staff) const noexcept;
    unsigned width() const noexcept { return width_; }
    const auto& layers() const noexcept { return layers_; }
private:
    HudSkin skin_;
    std::array<HudLayer,4> layers_{};
    std::array<std::string,4> keys_{};
    unsigned width_=0;
};

} // namespace reht2::presentation
