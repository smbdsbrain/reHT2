#pragma once

#include <reht2/model/sound.hpp>
#include <reht2/model/weather.hpp>
#include <reht2/model/trip.hpp>

#include <atomic>
#include <cstddef>

namespace reht2::presentation {

constexpr unsigned sample_rate = 24000;
using PcmBlock = std::array<std::int16_t,sample_rate/120>;

class Mixer {
public:
    [[nodiscard]] PcmBlock mix(const model::SoundBank& bank, const model::TripState& s) noexcept;

    bool ambient(PcmBlock&,const model::WeatherBank&,const model::WeatherFrame&,double speed,bool cabin) noexcept;
private:
    struct Voice { std::uint64_t phase = 0; bool playing = false; };
    std::array<Voice,model::voice_count> voices_{};
    std::array<Voice,model::weather_count> weather_{};
    std::uint64_t weather_tick_ = 0;
    std::uint64_t last_tick_ = 0;
};

// One producer, one callback. The callback never locks, decodes or calls a file API.
template<unsigned Channels> class SampleQueue {
    using Block=std::array<std::int16_t,Channels*std::tuple_size<PcmBlock>::value>;
public:
    [[nodiscard]] bool send(const Block& block) noexcept;
    [[nodiscard]] unsigned pending() const noexcept {
        return (write_.load(std::memory_order_relaxed)-read_.load(std::memory_order_acquire))/Channels;
    }
    void receive(std::uint8_t* output, std::size_t bytes) noexcept;
    unsigned underruns() const noexcept { return underruns_.load(std::memory_order_relaxed); }

private:
    static constexpr unsigned capacity = Channels*4096;
    static_assert(std::atomic<unsigned>::is_always_lock_free);
    std::array<std::int16_t,capacity> pcm_{};
    std::atomic<unsigned> read_{0}, write_{0}, underruns_{0};
};

using PcmQueue=SampleQueue<1>;
using StereoQueue=SampleQueue<2>;
using Stereo=std::array<std::int16_t,2*std::tuple_size<PcmBlock>::value>;

} // namespace reht2::presentation
