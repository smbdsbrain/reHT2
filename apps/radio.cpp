#include "radio.hpp"
#include "delivery_io.hpp"

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <set>

namespace delivery_io {
using namespace reht2;
namespace {
using sim::RadioKey;
using sim::RadioMode;
using sim::Reception;
using sim::Radio;

constexpr std::array<std::string_view,17> keys{"toggle","next","previous","call","back","order","scan",
                                               "yield","dump","confirm","help","waive","escort","detain","truce","attack","target"};
constexpr std::array<std::string_view,4> modes{"off","tuning","talking","catalog"};
constexpr std::array<std::string_view,6> replies{"ok","empty","lost","unavailable","refused","funds"};
constexpr std::array<std::string_view,5> roles{"police","mafia","rival","dealer","driver"};
constexpr std::size_t command_limit=4096;

RadioKey key_from(std::string_view s) {
    for (std::size_t i=0;i<keys.size();++i)
        if (s==keys[i]) return static_cast<RadioKey>(i);
    throw std::invalid_argument("invalid_radio_key");
}

void display(std::ostream& out,const Radio& radio) {
    out << "\"mode\":\"" << modes[static_cast<std::size_t>(radio.mode())] << "\",\"selected\":";
    if (radio.selected()) out << radio.selected()->id;
    else out << "null";
    out << ",\"stations\":[";
    bool comma=false;
    for (const auto& station:radio.stations()) if (station) {
        if (comma) out << ',';
        comma=true;
        out << "[\"" << roles[static_cast<std::size_t>(station->channel)] << "\"," << station->id << ','
            << std::llround(station->metres*1000) << ',' << station->revision << ']';
    }
    out << ']';
}

void display(std::ostream& out,const session::Delivery& run,std::uint32_t service_tick) {
    display(out,run.radio());
    if (const auto& offer=run.pending_offer()) {
        out << ",\"offer\":{\"driver\":" << offer->driver << ",\"request\":\""
            << (offer->request==sim::RivalRequest::dump ? "dump" : "yield")
            << "\",\"price_micro\":" << offer->price_micro << '}';
    }
    if (run.radio_target()) out << ",\"target\":" << run.radio_target();
    if (const auto& deal=run.street_offer()) {
        out << ",\"offer\":{\"station\":" << deal->station.id << ",\"request\":\""
            << keys[static_cast<std::size_t>(deal->request)] << "\",\"price_micro\":" << deal->price_micro
            << ",\"rival\":" << deal->rival << '}';
    }
    if (const auto& help=run.pending_help()) {
        out << ",\"offer\":{\"helper\":" << help->station.id << ",\"request\":\"help\""
            << ",\"price_micro\":" << help->quote.price_micro
            << ",\"fuel_ul\":" << std::llround(help->quote.litres*1e6) << '}';
    }
    if (service_tick && service_tick==run.state().tick)
        out << ",\"service_micro\":" << run.calls().back().paid_micro << ",\"cash_micro\":" << run.balance_micro();
    if (run.radio_spent_micro())
        out << ",\"spent_micro\":" << run.radio_spent_micro() << ",\"balance_micro\":" << run.balance_micro();
}
} // namespace

void schedule(RadioProgram& program,const std::string& value) {
    const auto at=value.find('@');
    if (at==std::string::npos || program.size()>=command_limit)
        throw std::invalid_argument("invalid_radio_command");
    const auto tick=number(value.substr(at+1));
    if (!tick || tick>model::hz*model::max_seconds || (!program.empty() && tick<program.back().tick))
        throw std::invalid_argument("invalid_radio_tick");
    program.push_back({tick,key_from(value.substr(0,at))});
}

RadioFeed::RadioFeed(const RadioProgram& program,const session::Employment* company,
                     std::uint64_t clock,bool live)
    : program_(program),market_(company && company->market() ? &*company->market() : nullptr),
      clock_(company ? company->now() : clock),live_(live) {}

void RadioFeed::send(session::Delivery& run,RadioKey key,bool automatic) {
    const auto tick=run.state().tick;
    if (clock_>std::numeric_limits<std::uint64_t>::max()-tick)
        throw std::invalid_argument("invalid_radio_clock");
    const auto before=run.calls().size();
    const auto result=run.press_radio(key,market_,clock_+tick);
    service_tick_=run.calls().size()!=before ? tick : 0;
    if (automatic && result!=Reception::lost) return;
    last_=result;
    if (logged_) events_ << ',';
    logged_=true;
    events_ << "{\"tick\":" << tick << ",\"command\":\""
            << (automatic ? "refresh" : keys[static_cast<std::size_t>(key)]) << "\",\"result\":\""
            << replies[static_cast<std::size_t>(result)] << "\",";
    display(events_,run,service_tick_);
    events_ << '}';
}

void RadioFeed::step(session::Delivery& run) {
    const auto tick=run.state().tick;
    if (next_<program_.size() && program_[next_].tick==tick) {
        while (next_<program_.size() && program_[next_].tick==tick) send(run,program_[next_++].key,false);
    } else if (run.radio().mode()!=RadioMode::off && (tick%12==0 || run.finished()))
        send(run,RadioKey::scan,true);
}

void RadioFeed::command(session::Delivery& run,std::string_view key) {
    if (!live_ || ++commands_>command_limit) throw std::invalid_argument("invalid_radio_command");
    send(run,key_from(key),false);
}

void RadioFeed::feedback(std::ostream& out,const session::Delivery& run) const {
    if (!live_) return;
    out << ",\"cb\":{";
    if (last_) out << "\"result\":\"" << replies[static_cast<std::size_t>(*last_)] << "\",";
    display(out,run,service_tick_);
    out << '}';
}

void RadioFeed::report(std::ostream& out) const {
    if (live_ || !program_.empty())
        out << ",\"cb\":[" << events_.str() << "],\"cb_pending\":" << program_.size()-next_;
}

// Standalone numeric probe. The client extracts and classifies contacts from
// its own observations. Neither original files nor role flags enter the core.
int radio_scan() {
    const auto token=[] {
        std::string s;
        if (!(std::cin>>std::setw(65)>>s) || s.size()>64) throw std::invalid_argument("invalid_radio_scan");
        return s;
    };
    const auto point=[&] {
        model::Location pos{};
        for (auto& x:pos) {
            x=number<double>(token());
            if (!std::isfinite(x) || std::abs(x)>1e6) throw std::invalid_argument("invalid_radio_position");
        }
        return pos;
    };
    const auto samples=number(token());
    if (!samples || samples>512) throw std::invalid_argument("invalid_radio_count");
    std::ostringstream out;
    out << "{\"profile\":\"radio-v1\",\"samples\":[";
    for (std::uint32_t n=0;n<samples;++n) {
        const auto count=number(token());
        if (count>512) throw std::invalid_argument("invalid_radio_peers");
        const auto player=point();
        std::set<std::uint32_t> ids;
        Radio::Peers peers;
        for (std::uint32_t i=0;i<count;++i) {
            const auto id=number(token()),role=number(token());
            if (!id || !ids.insert(id).second || role>=Radio::channels)
                throw std::invalid_argument("invalid_radio_peer");
            peers.push_back({id,static_cast<sim::Channel>(role),point()});
        }
        Radio radio;
        radio.press(RadioKey::toggle,1,player,peers);
        if (n) out << ',';
        out << '{';
        display(out,radio);
        out << '}';
    }
    std::cin>>std::ws;
    if (!std::cin.eof()) throw std::invalid_argument("unexpected_radio_tail");
    std::cout << out.str() << "]}\n";
    return std::cout ? 0 : 1;
}
} // namespace delivery_io
