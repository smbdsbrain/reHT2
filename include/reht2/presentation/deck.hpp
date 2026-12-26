#pragma once

#include <reht2/model/road_sound.hpp>
#include <reht2/model/menu.hpp>
#include <reht2/model/sound.hpp>
#include <array>
#include <string_view>

namespace reht2::presentation {

enum class Channel : unsigned { master,engine,skid,player,feedback,count };
static_assert(model::AudioState{}.levels.size()==static_cast<unsigned>(Channel::count));

class Console {
public:
    using State=model::AudioState;
    static constexpr unsigned limit=State::max_tracks;
    // Empty entries retain their number when a requested source is unavailable.
    bool append(model::Sample clip);
    unsigned count() const noexcept { return unsigned(tracks_.size()); }
    unsigned available() const noexcept { return available_; }
    unsigned level(Channel c) const noexcept { return live_.levels[static_cast<unsigned>(c)]; }
    bool playing() const noexcept { return live_.playing; }
    unsigned track() const noexcept { return available_ ? live_.index+1 : 0; }
    std::uint64_t position() const noexcept { return live_.phase; }
    std::int16_t sample() noexcept;
    // All changes made between open and apply, including transport changes,
    // belong to a draft. No clocks advance while the panel is open.
    bool command(std::string_view command) noexcept;
    bool open() const noexcept { return editing_; }
    bool pointer(double x,double y,int width,int height,bool click) noexcept;
    model::MenuView screen() const;
    const State& state() const noexcept { return live_; }
    bool restore(State) noexcept;
private:
    void move(State&,bool forward) const noexcept;
    void seek(State&,bool forward) const noexcept;
    State live_{},draft_{};
    std::vector<model::Sample> tracks_;
    unsigned row_=0,available_=0;
    bool editing_=false;
};
} // namespace reht2::presentation
