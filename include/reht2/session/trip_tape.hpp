#pragma once
#include <reht2/session/road_desk.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/base/reader.hpp>

namespace reht2::session {
// RHTU stores inputs only. A resumed run must reproduce the end stamp
// before it may accept new commands or publish a receipt.
struct InputRun {
    std::uint32_t count=0;
    model::TripInput input;
    bool parked=false;
};
class TripTape {
public:
    static constexpr unsigned max_ticks=model::hz*model::max_seconds;
    static constexpr std::size_t limit=72+12ull*(max_ticks+2*RoadDesk::limit);
    static std::optional<TripTape> read(base::ByteView);
    std::vector<std::uint8_t> save(std::uint64_t start,std::uint64_t end,const RoadDesk&,unsigned visited,
                                   const HeldControls& held={}) const;
    bool sample(model::TripInput,bool park);
    bool device(sim::SkyAction);
    unsigned ticks() const noexcept { return ticks_; }
    auto start() const noexcept { return start_; }
    auto end() const noexcept { return end_; }
    auto visited() const noexcept { return visited_; }
    const auto& controls() const noexcept { return controls_; }
    const auto& runs() const noexcept { return runs_; }
    const auto& commands() const noexcept { return commands_; }
    const auto& switches() const noexcept { return switches_; }
private:
    HeldControls controls_{};
    std::uint64_t start_=0,end_=0;
    unsigned ticks_=0,visited_=0;
    std::vector<InputRun> runs_;
    std::vector<std::pair<unsigned,RoadKey>> commands_;
    std::vector<std::pair<unsigned,sim::SkyAction>> switches_;
};
bool valid_trip_tape(base::ByteView);
} // namespace reht2::session
