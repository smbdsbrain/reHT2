#pragma once

#include <reht2/sim/weather.hpp>
#include <reht2/ports/store.hpp>
#include <filesystem>
#include <ostream>
#include <stdexcept>
#include <vector>

namespace sky_io {
struct Options {
    bool enabled=false;
    std::optional<unsigned> zone,days,fair,start;
    std::filesystem::path load,save;
    struct Event {
        std::uint64_t tick;
        reht2::sim::SkyCommand command;
    };
    std::vector<Event> events;
    bool accept(const std::vector<std::string>&,std::size_t&);
    reht2::sim::Weather begin(const reht2::ports::IReadStore&,std::uint64_t edition,
                              std::uint64_t elapsed=0) const;
    reht2::sim::Weather begin(reht2::model::Climate,std::uint64_t edition,std::uint64_t elapsed=0) const;
    void finish(const std::filesystem::path&,std::uint64_t,const reht2::sim::Weather&,std::size_t) const;
    template<class Apply> void at(std::uint64_t tick,std::size_t& cursor,Apply apply) const {
        while (cursor<events.size() && events[cursor].tick==tick) {
            if (!apply(events[cursor].command)) throw std::invalid_argument("invalid_sky_event");
            ++cursor;
        }
    }
};
void write(std::ostream&,const reht2::model::WeatherFrame&);
inline constexpr const char* help=
    "  [--weather] [--climate 0..8] [--day-length 0..100] [--fair 0..100] [--clock-second 0..86399]\n"
    "  [--sky ACTION@TICK] (wiper, low, high, off, zone.N, days.N, fair.N, bolt.METRES)\n"
    "  [--weather-load FILE] [--weather-save FILE]\n";
} // namespace sky_io
