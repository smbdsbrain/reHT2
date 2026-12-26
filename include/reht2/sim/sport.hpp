#pragma once
#include <reht2/model/sport.hpp>
#include <reht2/sim/circuit.hpp>
#include <reht2/sim/collision.hpp>
#include <string_view>

namespace reht2::sim {

bool racer_name(std::string_view) noexcept;
bool same_name(std::string_view,std::string_view) noexcept;
bool roster_visible(const model::SportFrame&) noexcept;
void classify(model::SportFrame&) noexcept;
constexpr unsigned victory=1000;
struct Progress {
    model::RoadPosition road{};
    LapState lap{};
};
model::SportEvent passage(const model::Arena&,model::Entrant&,Progress&,const model::TruckPose& before,unsigned elapsed);
void play_ball(const model::Arena&,model::SportFrame&,const std::array<double,model::seats>& masses);

enum class Admission : unsigned { ok,closed,incompatible,duplicate,full,invalid };
struct Entry {
    Admission result;
    unsigned id;
};

// The host alone advances the world. The arena and TECH catalogue outlive a round.
class Contest {
public:
    Contest(const model::Arena&,const std::vector<model::VehicleSpec>&,model::GameOptions,std::uint64_t dataset);
    const model::SportFrame& frame() const noexcept { return frame_; }
    Entry join(model::Contestant,std::uint64_t dataset,unsigned version);
    bool configure(unsigned host,const model::Arena&,model::GameOptions);
    bool load(unsigned host);
    bool ready(unsigned id,unsigned round);
    bool start(unsigned host);
    bool cancel(unsigned host);
    bool leave(unsigned id);
    bool control(unsigned id,unsigned round,unsigned sequence,model::SportInput);
    bool step();
    unsigned place(unsigned id) const noexcept;
    static constexpr unsigned protocol=1;
private:
    struct Driver {
        model::SportInput input{};
        model::DriveState drive{};
        Progress route{};
        unsigned last=0,idle=0;
        bool held=false;
        std::array<unsigned,model::seats+1> touched{};
    };
    void line_up(unsigned);
    bool wrap();
    const model::Arena* arena_;
    const std::vector<model::VehicleSpec>& fleet_;
    std::uint64_t dataset_;
    unsigned counter_=0;
    model::SportFrame frame_{};
    std::array<Driver,model::seats> drivers_{};
    TrackSurface floor_{};
    Fences fences_{};
};
} // namespace reht2::sim
