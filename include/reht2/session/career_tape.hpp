#pragma once
#include <reht2/session/road_desk.hpp>
#include <reht2/session/drive.hpp>
#include <reht2/base/reader.hpp>
#include <optional>
#include <string>
#include <vector>

namespace reht2::session {
// RHTK stores an opening RHTC and the input stream across all contracts.
// Use completed world ticks, never the active consignment's local clock.
struct CareerMark {
    std::uint64_t start=0,end=0;
    unsigned visited=0,pickup=0,aim=0;
    model::DepotAction pending=model::DepotAction::none;
    bool initial_load=false,parked=false;
};
struct CareerCommand {
    unsigned tick=0;
    std::string name;
    std::uint64_t value=0;
};
struct CareerRun {
    std::uint32_t count=0;
    model::TripInput input{};
    model::DepotAction action=model::DepotAction::none;
    bool parked=false,pilot=false;
};
class CareerTape {
public:
    static constexpr unsigned max_ticks=24*3600*model::hz, max_runs=2*1024*1024, max_events=65536;
    static constexpr std::size_t limit=32ull*1024*1024;
    static std::optional<CareerTape> begin(std::vector<std::uint8_t> company);
    static std::optional<CareerTape> read(base::ByteView);
    bool sample(model::TripInput,model::DepotAction,bool parked,bool pilot);
    bool event(std::string name,std::uint64_t value=0);
    std::vector<std::uint8_t> save(CareerMark,const HeldControls& held={}) const;
    const auto& opening() const noexcept { return company_; }
    const auto& controls() const noexcept { return controls_; }
    const auto& runs() const noexcept { return runs_; }
    const auto& commands() const noexcept { return commands_; }
    const auto& mark() const noexcept { return mark_; }
    unsigned ticks() const noexcept { return ticks_; }
private:
    HeldControls controls_{};
    CareerMark mark_{};
    unsigned ticks_=0;
    std::vector<std::uint8_t> company_;
    std::vector<CareerRun> runs_;
    std::vector<CareerCommand> commands_;
};
bool valid_career_tape(base::ByteView);
} // namespace reht2::session
