#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/model/film.hpp>
#include <optional>
#include <string_view>

namespace reht2::session {
// Frame 0 is the view at the start of the session. A final short interval
// records the last live state even if the driver quits between samples.
class Film {
public:
    static constexpr unsigned fps=30,step=model::hz/fps;
    static constexpr unsigned max_frames=fps*model::max_seconds+1;
    static constexpr std::size_t limit=64*1024*1024;
    Film(std::uint64_t dataset,std::uint64_t edition,std::size_t budget=limit);
    bool append(const model::FilmFrame&);
    bool finish();
    bool ready() const noexcept { return ready_; }
    unsigned count() const noexcept { return static_cast<unsigned>(index_.size()); }
    unsigned ticks() const noexcept { return ticks_; }
    base::ByteView bytes() const noexcept { return {bytes_.data(),bytes_.size()}; }
    std::optional<model::FilmFrame> at(unsigned) const;
    static std::optional<Film> open(std::vector<std::uint8_t>,std::uint64_t dataset,std::uint64_t edition);
private:
    std::vector<std::uint8_t> bytes_,last_;
    std::vector<unsigned> index_;
    std::size_t budget_;
    unsigned ticks_=0;
    bool ready_=false;
};
enum class Transport : unsigned { faster=208,slower,play,reverse,pause,next,previous,home,exit };
std::optional<Transport> transport(std::string_view command) noexcept;
class Projector {
public:
    explicit Projector(unsigned frames);
    int speed() const noexcept { return rate_; } // tenths of normal speed
    unsigned position() const noexcept { return frame_; }
    unsigned last() const noexcept { return last_; }
    bool closed() const noexcept { return closed_; }
    void command(Transport) noexcept;
    void seek(unsigned) noexcept;
    void elapse(unsigned micros) noexcept;
    void focus(bool) noexcept;
    bool running() const noexcept { return !closed_ && focused_ && rate_!=0; }
    static std::optional<Transport> button(double x,double y,int width,int height) noexcept;
private:
    unsigned frame_=0,last_=0;
    int rate_=10;
    std::uint64_t fraction_=0;
    bool focused_=true,closed_=false;
};
bool film_name(std::string_view name) noexcept;
} // namespace reht2::session
