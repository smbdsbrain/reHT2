#pragma once

#include <reht2/model/weather.hpp>
#include <memory>
#include <optional>

namespace reht2::sim {

enum class SkyAction : unsigned { zone,days,fair,wiper,low,high,off,lightning };
struct SkyCommand {
    SkyAction action;
    unsigned value=0;
};

// Solar time is a rational number with a denominator of day_ticks().
// Rain, the road and cabin devices always run on the 120 Hz physics clock.
struct WeatherState {
    model::WeatherSettings options{};
    std::uint64_t tick=0,solar=0;
    unsigned day=0,previous=0,transition=0;
    unsigned water=0,glass=0,stroke=0,flash=0,delay=0;
    bool wiping=false,thunder=false,swipe=false;
    model::Beam lights=model::Beam::off;
    unsigned day_ticks() const noexcept { return (72+18*options.days)*120; }
    bool valid() const noexcept;
};

class Weather {
public:
    static std::optional<Weather> create(const model::Climate&,std::uint64_t elapsed=0);
    static std::optional<Weather> resume(const model::Climate&,const WeatherState&);
    const auto& state() const noexcept { return state_; }
    const auto& frame() const noexcept { return frame_; }
    auto key() const noexcept { return data_->key; }
    bool command(SkyCommand) noexcept;
    void step(double speed) noexcept;
private:
    explicit Weather(const model::Climate& data) : data_(std::make_shared<const model::Climate>(data)) {}
    void sample() noexcept;
    std::shared_ptr<const model::Climate> data_;
    WeatherState state_{};
    model::WeatherFrame frame_{};
};
} // namespace reht2::sim
