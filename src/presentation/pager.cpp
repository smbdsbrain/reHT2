#include <reht2/presentation/pager.hpp>

#include <algorithm>
#include <cmath>
#include <charconv>

namespace reht2::presentation {

std::optional<std::string> substitute(std::string_view text,const Argument& value) {
    if (text.empty() || text.size()>512) return {};
    std::string out;
    bool used=false;
    for (std::size_t i=0;i<text.size();++i) {
        if (text[i]!='%') { out.push_back(text[i]); continue; }
        if (++i==text.size()) return {};
        const auto c=text[i];
        if (c=='%') { out.push_back('%'); continue; }
        if (used) return {};
        used=true;
        if (c=='s') {
            const auto* name=std::get_if<std::string>(&value);
            if (!name || name->size()>128) return {};
            out+=*name;
        } else if (c=='d') {
            const auto* n=std::get_if<std::int64_t>(&value);
            if (!n) return {};
            out+=std::to_string(*n);
        } else if (c=='g') {
            const auto* n=std::get_if<double>(&value);
            if (!n || !std::isfinite(*n)) return {};
            char buffer[48];
            const auto digits=std::to_chars(buffer,buffer+sizeof(buffer),*n,std::chars_format::general,6);
            if (digits.ec!=std::errc{}) return {};
            out.append(buffer,digits.ptr);
        } else return {};
    }
    if (used==std::holds_alternative<std::monostate>(value)) return {};
    return out;
}

void Pager::volume(unsigned percent) noexcept {
    volume_=std::min(percent,100u);
    if (!volume_) remaining_=0;
}

bool Pager::post(std::string key,std::string text,Urgency priority) {
    if (key.empty() || key.size()>64 || text.size()>640) return false;
    if (queue_.size()==queue_limit) {
        ++dropped_;
        if (queue_.back().priority>=priority) return false;
        queue_.pop_back();
    }
    Notice item{now_,std::move(key),std::move(text),priority,false,++serial_};
    const auto after=std::find_if(queue_.begin(),queue_.end(),[&](const Notice& n) {
        return n.priority<priority;
    });
    queue_.insert(after,item);
    if (history_.size()==capacity) history_.pop_back();
    history_.push_front(std::move(item));
    return true;
}

bool Pager::advance(std::uint64_t tick,bool paused) {
    if (tick<last_ || tick>(std::uint64_t{1}<<48)) return false;
    if (!paused) now_+=tick-last_;
    last_=tick;
    paused_=paused;
    if (active_ && now_>=until_) {
        active_.reset();
        browsing_=false;
    }
    return true;
}

void Pager::present() {
    if (paused_ || queue_.empty()) return;
    // Keep an interrupted item in history, with its original timestamp.
    if (active_ && (queue_.front().priority<=active_->priority || browsing_)) return;
    active_=std::move(queue_.front());
    queue_.pop_front();
    until_=now_+duration;
    browsing_=false;
    if (volume_) {
        ++signals_;
        remaining_=sample_rate/10;
    }
}

bool Pager::browse() {
    if (paused_ || history_.empty()) return false;
    if (!browsing_) cursor_=0;
    else {
        const auto it=std::find_if(history_.begin(),history_.end(),[&](const Notice& n){
            return n.serial==active_->serial;
        });
        cursor_=it==history_.end() ? 0u : (static_cast<unsigned>(it-history_.begin())+1)%static_cast<unsigned>(history_.size());
    }
    auto& item=history_[cursor_];
    item.read=true;
    for (auto& pending:queue_) if (pending.serial==item.serial) pending.read=true;
    active_=item;
    until_=now_+duration;
    browsing_=true;
    return true;
}

unsigned Pager::unread() const noexcept {
    return static_cast<unsigned>(std::count_if(history_.begin(),history_.end(),[](const auto& n){ return !n.read; }));
}

PcmBlock Pager::audio() noexcept {
    PcmBlock pcm{};
    if (paused_) return pcm;
    constexpr unsigned size=sample_rate/10;
    for (auto& sample:pcm) {
        if (!remaining_) break;
        const auto phase=size-remaining_;
        const auto envelope=std::min({phase,remaining_,120u});
        const int wave=std::abs(static_cast<int>(phase%24)-12)-6;
        sample=static_cast<std::int16_t>(wave*static_cast<int>(volume_*envelope)/6);
        --remaining_;
    }
    return pcm;
}
} // namespace reht2::presentation
