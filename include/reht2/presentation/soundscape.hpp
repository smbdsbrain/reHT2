#pragma once

#include <reht2/model/devices.hpp>
#include <reht2/model/road_sound.hpp>
#include <reht2/model/vehicle.hpp>
#include <reht2/presentation/deck.hpp>
#include <reht2/presentation/mixer.hpp>

namespace reht2::presentation {

struct WheelPulse {
    // Impulse at the wheel, positive left. Both signed and magnitude-only devices are supported.
    int force=0;
    unsigned ticks=0;
    bool step(const model::TripState& before,const model::TripState& after,
              double impact,double side,unsigned level) noexcept;
};

struct Emitter {
    std::uint32_t id=0;
    model::Cue cue=model::Cue::pass;
    double gain=0,pan=0,pitch=1;
    unsigned priority=0;
};
struct SoundFrame {
    std::uint64_t clock=0;
    bool cabin=false,shelter=false,night=false;
    // A real running-gear frame overrides estimates from pedals and road.
    bool measured=false,supported=false,loose=false,locked=false,spinning=false;
    bool shot=false,bullet=false;
    double bearing=0;
    bool pager=false,photo=false,detector=false,fill=false,repair=false;
    double water=0,wet=0,look=0;
    model::Fire fire=model::Fire::clear;
    model::HornCue horn{};
    model::Cue reply=model::Cue::count;
    double impact=0,side=0;
    unsigned contacts=0;
    void hit(double severity,double pan) noexcept;
    // Keep at most six world voices, with stable order independent of road traversal.
    std::array<Emitter,6> nearby{};
    unsigned count=0;
    void listen(const model::TripState& listener,model::Cue cue,std::uint32_t id,
                model::RoadPoint position,double speed,double yaw) noexcept;
};

struct MixLog {
    std::array<unsigned,model::index(model::Cue::count)> starts{};
    unsigned frames=0,spatial=0,overlaps=0,skipped=0,ducked=0,echoes=0;
    unsigned samples(model::Cue cue) const noexcept { return starts[model::index(cue)]; }
};
class Soundscape {
public:
    using Cue=model::Cue;
    [[nodiscard]] Stereo mix(const model::RoadBank&,const SoundFrame&,const model::VehicleSpec&,
        const model::TripState& before,const model::TripState& after,const model::TripInput&,
        const PcmBlock& weather,Console&) noexcept;
    const auto& log() const noexcept { return log_; }
    void reset() noexcept;
private:
    struct Voice {
        std::uint64_t phase=0;
        std::uint32_t id=0;
        Cue cue=Cue::count;
        double gain=0,pan=0,pitch=1;
        bool loop=false;
    };
    void loop(Cue,double gain,double pitch=1.) noexcept;
    void once(Cue,double gain,double pan=0.) noexcept;
    Voice& channel(Cue c) noexcept { return local_[model::index(c)]; }
    std::array<Voice,model::index(Cue::count)> local_{};
    std::array<Voice,6> distant_{};
    std::array<std::int16_t,2*sample_rate/20> reflections_{};
    unsigned write_=0,quiet_=0;
    std::uint64_t last_=0;
    bool burnt_=false,reflecting_=false;
    MixLog log_{};
};
} // namespace reht2::presentation
