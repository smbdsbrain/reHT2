#pragma once

#include <reht2/model/hud.hpp>
#include <reht2/sim/licences.hpp>

namespace reht2::session {
class Delivery;
class Employment;

model::PermitPanel remaining(const sim::Licences&,std::uint64_t now) noexcept;
// Pass the ledger at departure. A licence granted on arrival belongs to
// this receipt. Any later hire or employee trip belongs to the next view.
model::Hud dashboard(const Delivery&,const Employment* departure=nullptr) noexcept;

} // namespace reht2::session
