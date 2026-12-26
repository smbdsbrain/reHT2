#pragma once
#include <reht2/session/detail/record.hpp>
#include <reht2/session/cab.hpp>
#include <reht2/sim/economy.hpp>
#include <reht2/sim/encounter.hpp>

namespace reht2::session::detail {
bool write_job(Writer&,const sim::Haul&,std::uint64_t);
bool read_job(base::Reader&,sim::Haul&,std::uint64_t);
bool write_cabs(Writer&,const Control&,const sim::Competition&,std::uint64_t,const sim::Contacts&);
bool read_cabs(base::Reader,Control&,sim::Competition&,const sim::Companies&,const sim::Market::Fleet&,
               std::uint64_t,sim::Contacts*);
bool write_haulage(Writer&,const sim::Haulage&,std::uint64_t supply,std::uint64_t now);
bool read_haulage(base::Reader,sim::Haulage&,std::uint64_t& supply,std::uint64_t now,const sim::Carriers&,bool has_cabs=false);
} // namespace reht2::session::detail
