#include <reht2/sim/access.hpp>
#include <reht2/sim/manifest.hpp>

namespace reht2::sim {

bool Access::permits(const Manifest& book,unsigned tick) noexcept {
    for (const auto& card:book.cargo())
        if (card.post.target==town && tick<=book.deadline(card)) return true;
    return false;
}

Access::Event Access::visit(unsigned marker,bool permit,bool disabled,PatrolLog& patrol,unsigned now) noexcept {
    const bool changed=marker && marker<=3 && marker!=current_;
    if (changed) {
        earlier_=previous_;
        previous_=current_;
        current_=marker;
        since_=now;
        ++changes_;
    }
    if (marker==2) {
        // This releases the stop request, never pays or cancels an outstanding bill.
        const bool ended=patrol.restricted();
        patrol.warning=0;
        if (ended) ++cleared_;
        if (previous_==3 && !latched_ && !permit) {
            latched_=true;
            last_warning_=now;
            ++warnings_;
            return Event::warn;
        }
        if (ended) return Event::clear;
    }
    if (patrol.restricted() && disabled) {
        patrol.warning=0;
        ++disabled_;
        return Event::disabled;
    }
    if (marker==1) {
        latched_=false;
        if (earlier_==3) {
            if (permit) {
                if (changed) {
                    ++admitted_;
                    return Event::admit;
                }
            } else if (!disabled && !patrol.restricted()) {
                ++violations_;
                ++patrol.alerts;
                patrol.since=now;
                patrol.warning=PatrolLog::no_entry;
                return Event::enter;
            }
        }
    }
    return Event::none;
}

} // namespace reht2::sim
