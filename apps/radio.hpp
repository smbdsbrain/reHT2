#pragma once

#include <reht2/session/radio.hpp>
#include <sstream>
#include <string_view>

namespace delivery_io {
struct RadioEvent {
    std::uint32_t tick;
    reht2::sim::RadioKey key;
};
using RadioProgram=std::vector<RadioEvent>;
void schedule(RadioProgram& program,const std::string& value);
int radio_scan();

class RadioFeed {
public:
    RadioFeed(const RadioProgram& program,const reht2::session::Employment* company,
              std::uint64_t clock,bool live);
    void step(reht2::session::Delivery& run);
    void command(reht2::session::Delivery& run,std::string_view key);
    void feedback(std::ostream& out,const reht2::session::Delivery& run) const;
    void report(std::ostream& out) const;
    bool live() const noexcept { return live_; }
private:
    const RadioProgram& program_;
    const reht2::sim::Market* market_;
    std::uint64_t clock_;
    std::size_t next_=0,commands_=0;
    bool live_,logged_=false;
    std::uint32_t service_tick_=0;
    std::optional<reht2::sim::Reception> last_;
    std::ostringstream events_;
    void send(reht2::session::Delivery& run,reht2::sim::RadioKey key,bool automatic);
};
} // namespace delivery_io
