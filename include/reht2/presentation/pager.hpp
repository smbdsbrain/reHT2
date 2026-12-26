#pragma once

#include <reht2/presentation/mixer.hpp>
#include <reht2/model/delivery.hpp>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace reht2::presentation {

using Argument=std::variant<std::monostate,std::string,std::int64_t,double>;
// Restricted substitution, with no variadic format call on external text.
std::optional<std::string> substitute(std::string_view text,const Argument& value={});

// A zero contract debit cannot identify the cause of the loss.
inline constexpr std::string_view cargo_notice(std::string_view event) noexcept {
    if (event=="seized") return "LOAD_SEIZED";
    if (event=="robbed") return "ATTACKED_BY_MAFIA";
    return {};
}

enum class Urgency { news,order,hazard };
struct Notice {
    std::uint64_t time=0;
    std::string key,text;
    Urgency priority=Urgency::news;
    bool read=false;
    unsigned serial=0;
};
class Pager {
public:
    static constexpr unsigned capacity=8,queue_limit=32,duration=4*model::hz;
    bool post(std::string key,std::string text,Urgency priority=Urgency::news);
    // Time is counted in active simulation ticks. Drain a group of
    // simultaneous events before selecting the next visible message.
    bool advance(std::uint64_t tick,bool paused=false);
    void present();
    bool browse();
    void volume(unsigned percent) noexcept;
    const Notice* current() const noexcept { return active_ ? &*active_ : nullptr; }
    const auto& history() const noexcept { return history_; }
    unsigned unread() const noexcept;
    std::size_t queued() const noexcept { return queue_.size(); }
    unsigned signals() const noexcept { return signals_; }
    unsigned dropped() const noexcept { return dropped_; }
    std::uint64_t time() const noexcept { return now_; }
    // Consume a short, original notification tone, including in a headless test.
    PcmBlock audio() noexcept;
private:
    std::deque<Notice> queue_,history_;
    std::optional<Notice> active_;
    std::uint64_t now_=0,last_=0,until_=0;
    unsigned serial_=0,signals_=0,dropped_=0,volume_=100,remaining_=0,cursor_=0;
    bool browsing_=false,paused_=false;
};
} // namespace reht2::presentation
