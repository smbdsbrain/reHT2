#include "trip_diary.hpp"

#include <cmath>
#include <iomanip>
#include <ostream>
#include <stdexcept>

namespace trip {
using namespace reht2;
using presentation::Urgency;

void RoadDiary::start(model::RoadSurvey survey) {
    *this=RoadDiary{};
    roads_.emplace(std::move(survey));
}

void RoadDiary::add(std::string_view key,std::int64_t value) {
    if (entries_.size()==limit) {
        entries_.pop_front();
        ++missed_;
    }
    entries_.push_back({pager_.time(),std::string(key),value});
}

void RoadDiary::post(std::string_view key,std::int64_t value,std::string text,Urgency priority) {
    add(key,value);
    pager_.post(std::string(key),std::move(text),priority);
}

void RoadDiary::command(std::uint64_t now,const session::RoadReply& reply) {
    if (reply.moved && roads_) roads_->leave(1);
    if (!std::holds_alternative<sim::RadioKey>(reply.key)) return;
    if (!pager_.advance(now)) throw std::logic_error("radio clock reversed");
    const auto action=std::get<sim::RadioKey>(reply.key);
    if (reply.result=="refused") post("cb_refused",reply.peer,"CB  REQUEST REFUSED",Urgency::order);
    else if (reply.result=="funds") post("cb_funds",reply.quote,"CB  NOT ENOUGH MONEY",Urgency::order);
    else if (reply.result=="lost") post("cb_lost",reply.peer,"CB  SIGNAL LOST",Urgency::news);
    else if (reply.result=="ok" && action==sim::RadioKey::call) add("cb_call",reply.peer);
    if (reply.debit) add("cb_cost",reply.debit);
    pager_.present();
}

bool RoadDiary::sample(std::uint64_t now,const session::Delivery& d,const model::TripState& pose,
                       const model::WeatherFrame* sky) {
    if (last_ && now==*last_) return false;
    if (!pager_.advance(now)) throw std::logic_error("road clock reversed");
    const auto& s=d.state();
    if (now<s.tick) throw std::logic_error("invalid contract time");
    if (!last_ || now-s.tick!=base_) {
        next_=place_=warning_=0;
        fines_=pending_=0;
        integrity_=100;
        // Switching cabs or starting at another warehouse must not turn
        // two short disconnected visits into a discovery.
        if (last_ && roads_) roads_->leave(1);
        base_=now-s.tick;
    }
    last_=now;
    if (!region_ || *region_!=pose.region) {
        region_=pose.region;
        ++regions_;
        add("region",pose.region);
    }
    const bool wet=sky && sky->night && sky->rain>0 && !sky->shelter;
    if (wet) ++dark_rain_;
    if (night_rain_!=wet) {
        night_rain_=wet;
        add("night_rain",wet);
    }
    bool opened=false;
    if (roads_) {
        const auto id=roads_->observe(1,d.position());
        if (id) {
            post("shortcut",*id,"NEW SHORTCUT",Urgency::news);
            opened=true;
        }
    }
    const auto* traffic=d.race() && d.race()->stream() ? &*d.race()->stream() : nullptr;
    if (traffic) {
        const auto pending=traffic->law().pending().amount();
        if (pending!=pending_) add("pending",pending_=pending);
        const auto warning=traffic->patrols().warning;
        if (warning!=warning_) {
            warning_=warning;
            if (warning) post("pursuit",warning,"POLICE  STOP",Urgency::hazard);
            else add("released");
        }
    }
    if (d.police_spent_micro()!=fines_) {
        const auto amount=d.police_spent_micro()-fines_;
        post("fine",amount,"POLICE  $ "+std::to_string(amount/1000000),Urgency::order);
        fines_=d.police_spent_micro();
    }
    if (!d.empty_run() && (s.phase==model::Phase::driving || d.success())) {
        const auto place=d.place();
        if (place!=place_) add("rank",place_=place);
        const auto intact=std::lround(100*d.integrity());
        if (intact<integrity_) post("integrity",intact,"CARGO  "+std::to_string(intact)+" / 100",Urgency::order);
        integrity_=intact;
    }
    // Process each event once, even on the last tick of a failed run.
    const auto& events=d.events();
    bool fleet=false;
    while (next_<events.size()) {
        const auto& name=events[next_++].name;
        if (name=="contact" || name=="wall" || name=="fleet_contact") {
            // A fleet impact emits a source marker and the general
            // physical response. Only count the original encounter.
            if (name=="contact" && fleet) continue;
            if (name=="fleet_contact") fleet=true;
            ++contacts_;
            add(name);
        } else if (name=="rival_arrived") post(name,0,"RIVAL FINISHED",Urgency::order);
        else if (name=="expired") post(name,d.transaction_micro(),"ORDER EXPIRED",Urgency::hazard);
        else if (name=="forfeited") post(name,d.transaction_micro(),"ORDER CANCELLED",Urgency::hazard);
        else if (name=="paid") post(name,d.transaction_micro(),"DELIVERED",Urgency::order);
        else if (name=="seized" || name=="robbed" || name=="tank_ignited")
            post(name,d.transaction_micro(),name=="seized" ? "LOAD SEIZED" : name=="robbed" ? "CARGO ROBBED" : "TANK FIRE",Urgency::hazard);
        else if (name=="loaded" || name=="delivered" || name=="arrived" ||
                 name=="air_fire" || name=="police_fire" || name=="gang_fire") add(name);
    }
    pager_.present();
    return opened;
}

bool RoadDiary::panel(model::RoadReading& r,const session::Delivery& d) const {
    // At the deadline the player can still be in the CB dialogue. The
    // settlement gets priority once the controls cease to be actionable.
    if (d.finished() && !d.events().empty()) {
        const auto& reason=d.events().back().name;
        if (reason!="expired" && reason!="forfeited") return false;
        r={r.cash,-d.transaction_micro()/1000000,d.place(),
           reason=="expired" ? 35u : 36u,16,16,11,true};
        return true;
    }
    const auto* msg=pager_.current();
    if (r.visible || !msg || msg->key!="shortcut" || d.state().phase!=model::Phase::driving) return false;
    r={r.cash,0,static_cast<unsigned>(roads().memory().opened.size()),34,24,20,11,true};
    return true;
}

void RoadDiary::reveal(model::RoadChart& chart) const {
    if (!roads_) return;
    for (const auto id:roads_->memory().opened)
        for (const auto link:roads_->branches().at(id).links) {
            auto& line=chart.lines.emplace_back();
            for (const auto& m:roads_->survey().links.at(link).marks)
                line.push_back({m.xyz[0],m.xyz[1],m.xyz[2]});
        }
}

void RoadDiary::report(std::ostream& out) const {
    if (!roads_) return;
    out << ",\"diary\":{\"regions\":" << regions_ << ",\"night_rain_ticks\":" << dark_rain_
        << ",\"contacts\":" << contacts_ << ",\"opened\":" << roads_->memory().opened.size()
        << ",\"signals\":" << pager_.signals() << ",\"unread\":" << pager_.unread()
        << ",\"missed\":" << missed_ << ",\"events\":[";
    bool first=true;
    for (const auto& e:entries_) {
        out << (first ? "[" : ",[") << e.tick << ',' << std::quoted(e.key) << ',' << e.value << ']';
        first=false;
    }
    out << "]}";
}
} // namespace trip
