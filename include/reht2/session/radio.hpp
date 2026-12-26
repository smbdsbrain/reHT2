#pragma once

#include <reht2/session/employment.hpp>
#include <reht2/sim/radio.hpp>

namespace reht2::session {
// Live contacts are derived from simulation objects. No file or input device
// is accessed here. IDs are local to the current world, zero means absent.
void radio_peers(sim::Radio::Peers& out,const Delivery* trip,const sim::Market* market,
                 std::uint64_t clock);
sim::Reception call_dealer(sim::Radio& radio,const model::Location& position,
                           const sim::Radio::Peers& peers,sim::Channel channel=sim::Channel::dealer);
std::optional<sim::SalesDesk> sales_desk(sim::Radio&,const model::Location&,const sim::Radio::Peers&);
sim::DealStatus radio_order(Employment& company,sim::Radio& radio,const model::Location& position,
                            const model::DealerCatalog& catalog,const sim::Market::Fleet& fleet,
                            sim::DealRequest request);
} // namespace reht2::session
