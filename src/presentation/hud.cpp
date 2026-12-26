#include <reht2/presentation/hud.hpp>
#include <reht2/model/delivery.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace reht2::presentation {

FuelGauge fuel_gauge(double fraction) noexcept {
    const auto level=fraction>0 ? std::min(9u,2+static_cast<unsigned>(std::min(1.,fraction)*8)) : 0u;
    return {level,level<=3,!(fraction>=.02)};
}
namespace {
unsigned display(double x) noexcept {
    if (!(x>0)) return 0;
    constexpr auto max=std::numeric_limits<unsigned>::max();
    return x>=max ? max : static_cast<unsigned>(x);
}
} // namespace

unsigned speed_reading(double speed_m_s,SpeedUnit unit) noexcept {
    const auto kmh=std::abs(speed_m_s)*3.6;
    return display(unit==SpeedUnit::mph ? kmh/1.6 : kmh);
}

Instruments instruments(const model::DriveState& drive,SpeedUnit unit) {
    return {speed_reading(drive.speed_m_s,unit),display(drive.rpm/100.),
            drive.gear>1 ? std::to_string(drive.gear-1) : drive.gear ? "N" : "R"};
}

std::string countdown(std::uint64_t ticks) {
    const auto seconds=ticks/model::hz;
    const auto minutes=seconds/60;
    return (minutes<10 ? "0" : "")+std::to_string(minutes)+
           (seconds%60<10 ? ":0" : ":")+std::to_string(seconds%60);
}

unsigned gauge(double value,double total,unsigned width) noexcept {
    if (!(total>0 && value>0) || !std::isfinite(total) || !std::isfinite(value)) return 0;
    return value>=total ? width : display(value/total*width);
}

InfoBars info_bars(const model::Hud& hud) noexcept {
    InfoBars bars;
    if (hud.order) {
        const auto& o=*hud.order;
        bars.estimate=gauge(static_cast<double>(o.estimate_micro),static_cast<double>(o.maximum_micro),99);
        bars.mass=gauge(o.load.kg,o.capacity.kg,76);
        bars.volume=gauge(o.load.m3,o.capacity.m3,76);
    }
    if (hud.vehicle_price) {
        const double cash=static_cast<double>(hud.cash_micro)/1e6;
        const double value=*hud.vehicle_price;
        const double total=cash+value>1 ? cash+value : 1;
        bars.capital=InfoBars::Capital{gauge(cash,total,158),gauge(value,total,158)};
    }
    return bars;
}

} // namespace reht2::presentation
