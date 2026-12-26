#pragma once

#include <reht2/model/hud.hpp>

namespace reht2::presentation {

enum class SpeedUnit { kmh, mph };
struct PanelUnits {
    SpeedUnit speed=SpeedUnit::kmh;
    bool english=false,euro=false;
};
struct TruckInfo {
    std::string truck,route,cargo;
    std::optional<unsigned> horsepower;
    model::Hud panel;
    model::Capacity capacity{};
    std::int64_t settlement=0;
    bool paid=false;
};
struct TruckCard {
    struct Field {
        std::string label,value;
        std::optional<unsigned> fill{}; // out of 76, as on F3
    };
    std::string title,footer;
    std::array<Field,13> rows;
};
std::string currency(std::int64_t micro,bool euro);
unsigned speed_reading(double speed_m_s,SpeedUnit) noexcept;
TruckCard truck_card(const TruckInfo&,PanelUnits);

struct FuelGauge { unsigned level; bool blink,warning; };
FuelGauge fuel_gauge(double fraction) noexcept;

struct Instruments {
    unsigned speed=0,rpm100=0;
    std::string gear;
};

// Reference F3 scale at 800 x 600. A missing garage leaves both
// financial segments unknown.
struct InfoBars {
    unsigned estimate=0,mass=0,volume=0;
    struct Capital { unsigned cash=0,vehicle=0; };
    std::optional<Capital> capital;
};
InfoBars info_bars(const model::Hud& hud) noexcept;

Instruments instruments(const model::DriveState&,SpeedUnit=SpeedUnit::kmh);
std::string countdown(std::uint64_t ticks);
unsigned gauge(double value,double total,unsigned width) noexcept;

} // namespace reht2::presentation
