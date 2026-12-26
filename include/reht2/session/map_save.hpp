#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/sim/shortcuts.hpp>

namespace reht2::session {
constexpr std::size_t map_save_limit=36+4*100000+56*sim::Shortcuts::max_drivers;
std::vector<std::uint8_t> save_map(const sim::Shortcuts&,std::uint64_t edition);
bool valid_map_file(base::ByteView);
bool load_map(sim::Shortcuts&,std::uint64_t edition,base::ByteView);
} // namespace reht2::session
