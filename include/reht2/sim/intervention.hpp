#pragma once

#include <reht2/sim/law.hpp>
#include <reht2/sim/radio.hpp>

namespace reht2::sim {

// Monetary offers are expressed in the same units as Delivery. The
// recipient's revision must still match when the driver confirms.
struct StreetOffer {
    Signal station;
    RadioKey request;
    std::int64_t price_micro;
    unsigned rival=0;
    std::int64_t debt_micro=0;
    bool same(const StreetOffer&) const noexcept;
};

std::int64_t illicit_cost(const model::Product&) noexcept;
std::int64_t street_price(RadioKey,std::int64_t debt,double pay,double margin) noexcept;

struct Intervention {
    enum class Threat { clear, demand, pursuing, escaped, robbed };
    // Working durations for the headless simulation, in ticks. The terms
    // are separate from the verified monetary rules.
    static constexpr unsigned term=60*model::hz,hold=10*model::hz,grace=5*model::hz;
    unsigned escorted_until=0,truce_until=0,held_until=0,held=0;
    unsigned guard=0,challenger=0,since=0,demands=0,escaped=0,robberies=0;
    unsigned accepted=0,refused=0,cheated=0,checks=0;
    Threat threat=Threat::clear;
    std::int64_t demand=0,taken=0;
    bool exempt=false,confiscated=false;
    bool covered(unsigned now) const noexcept { return now<escorted_until || now<truce_until; }
    bool delayed(unsigned now,unsigned driver) const noexcept { return now<held_until && driver && driver==held; }
    bool eligible(RadioKey,unsigned now) const noexcept;
    Reception resolve(TrafficLaw&,const StreetOffer&,unsigned now,bool willing,unsigned roll) noexcept;
    // A threat belongs to one active car, never to a reused traffic slot.
    // The return value requests surrender of the load instead of cash.
    bool follow(unsigned now,unsigned revision,double distance,double speed,double value,
                bool protected_now=false) noexcept;
    void release() noexcept;
};
} // namespace reht2::sim
