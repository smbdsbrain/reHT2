#include <reht2/sim/radio.hpp>

#include <cmath>

namespace reht2::sim {
namespace {
double squared_distance(const model::Location& a,const model::Location& b) noexcept {
    const double x=a[0]-b[0],y=a[1]-b[1],z=a[2]-b[2];
    return x*x+y*y+z*z;
}
} // namespace

bool Radio::in_range(const model::Location& a,const model::Location& b) noexcept {
    return squared_distance(a,b)<=range*range;
}

std::size_t Radio::count() const noexcept {
    std::size_t n=0;
    for (const auto& entry:stations_) if (entry) ++n;
    return n;
}

void Radio::move(bool next) {
    if (!selected_) return;
    auto i=static_cast<std::size_t>(selected_->channel);
    for (std::size_t n=0;n<channels;++n) {
        i=next ? (i+1)%channels : (i+channels-1)%channels;
        if (stations_[i]) {
            selected_=stations_[i];
            return;
        }
    }
}

bool Radio::tune(std::uint32_t self,const model::Location& position,const Peers& peers) {
    stations_={};
    std::optional<Signal> last, locked;
    for (const auto& p:peers) {
        const auto i=static_cast<std::size_t>(p.channel);
        if (!p.id || p.id==self || i>=channels) continue;
        const auto squared=squared_distance(p.position,position);
        if (!(squared<=range*range)) continue;
        const Signal signal{p.id,p.channel,p.revision,std::sqrt(squared)};
        if (selected_ && selected_->same(signal)) locked=signal;
        auto& winner=stations_[i];
        if (winner && winner->metres<signal.metres) continue;
        winner=signal;
        last=signal;
    }
    const bool lost=selected_ && !locked;
    // A live conversation follows the same vehicle, even if a closer one
    // becomes the top search result. Replacement is never a continuation.
    if (mode_!=RadioMode::tuning && locked) selected_=locked;
    else {
        mode_=RadioMode::tuning;
        const auto same=selected_ ? stations_[static_cast<std::size_t>(selected_->channel)] : last;
        selected_=same ? same : last;
    }
    return lost;
}

Reception Radio::press(RadioKey key,std::uint32_t self,const model::Location& position,const Peers& peers) {
    if (key==RadioKey::toggle && mode_!=RadioMode::off) {
        *this=Radio{};
        return Reception::ok;
    }
    if (mode_==RadioMode::off) {
        if (key!=RadioKey::toggle) return Reception::unavailable;
        mode_=RadioMode::tuning;
    }
    const auto before=selected_;
    if (tune(self,position,peers)) return Reception::lost;
    if (key==RadioKey::back) {
        if (mode_==RadioMode::catalog) mode_=RadioMode::talking;
        else if (mode_==RadioMode::talking) {
            mode_=RadioMode::tuning;
            selected_=stations_[static_cast<std::size_t>(selected_->channel)];
        } else *this=Radio{};
        return Reception::ok;
    }
    if (!selected_) return Reception::empty;
    if (key==RadioKey::scan || key==RadioKey::toggle) return Reception::ok;
    if (mode_==RadioMode::tuning) {
        if (key==RadioKey::next || key==RadioKey::previous) move(key==RadioKey::next);
        else if (key==RadioKey::call) {
            if (!before || !before->same(*selected_)) return Reception::lost;
            mode_=RadioMode::talking;
        } else return Reception::unavailable;
        return Reception::ok;
    }
    if (key==RadioKey::order && mode_==RadioMode::talking &&
        (selected_->channel==Channel::dealer || selected_->channel==Channel::mafia)) {
        mode_=RadioMode::catalog;
        return Reception::ok;
    }
    return Reception::unavailable;
}
} // namespace reht2::sim
