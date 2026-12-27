#pragma once

#include <reht2/adapters/sets.hpp>

namespace reht2::game {
adapters::Registry games(const std::vector<std::filesystem::path>& roots);
std::string fold(std::string key);
// Read-only preflight shared by the standalone launcher and the game.
std::map<std::string,std::string> inspect(const adapters::Mounted&, const adapters::Installation&);
std::filesystem::path profile_for(const adapters::Mounted&, const adapters::Installation&, const std::filesystem::path&);
void prepare_profile(const std::filesystem::path& path);
} // namespace reht2::game
