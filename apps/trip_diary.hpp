#pragma once

#include <reht2/model/chart.hpp>
#include <reht2/model/film.hpp>
#include <reht2/presentation/pager.hpp>
#include <reht2/session/road_desk.hpp>
#include <reht2/sim/shortcuts.hpp>
#include <iosfwd>

namespace trip {
// The world and the radio share a clock, but a change of contract
// restarts the local delivery clock. Never derive progress from the map.
class RoadDiary {
public:
    struct Entry {
        std::uint64_t tick;
        std::string key;
        std::int64_t value;
    };
    static constexpr unsigned limit=256;
    void start(reht2::model::RoadSurvey);
    auto& roads() { return roads_.value(); }
    const auto& roads() const { return roads_.value(); }
    const auto& entries() const { return entries_; }
    const auto& pager() const { return pager_; }
    unsigned missed() const { return missed_; }
    unsigned regions() const { return regions_; }
    unsigned dark_rain() const { return dark_rain_; }
    unsigned contacts() const { return contacts_; }
    bool sample(std::uint64_t now,const reht2::session::Delivery&,const reht2::model::TripState&,
                const reht2::model::WeatherFrame*);
    void command(std::uint64_t now,const reht2::session::RoadReply&);
    bool panel(reht2::model::RoadReading&,const reht2::session::Delivery&) const;
    void reveal(reht2::model::RoadChart&) const;
    void report(std::ostream&) const;
private:
    void add(std::string_view key,std::int64_t value=0);
    void post(std::string_view key,std::int64_t value,std::string text,reht2::presentation::Urgency priority);
    std::optional<reht2::sim::Shortcuts> roads_;
    reht2::presentation::Pager pager_;
    std::deque<Entry> entries_;
    std::size_t next_=0;
    std::uint64_t base_=0;
    std::optional<unsigned> region_;
    std::optional<std::uint64_t> last_;
    unsigned place_=0,regions_=0,dark_rain_=0,contacts_=0,missed_=0,warning_=0;
    long integrity_=100;
    std::int64_t fines_=0,pending_=0;
    bool night_rain_=false;
};
} // namespace trip
