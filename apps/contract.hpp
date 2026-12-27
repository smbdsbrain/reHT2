#pragma once
#include <reht2/adapters/sets.hpp>
#include <reht2/assets/provider.hpp>

namespace reht2::game {
int run_contract(const adapters::Mounted&, assets::DriveProvider&, const std::vector<std::string>&, bool headless);
}
