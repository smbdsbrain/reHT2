#pragma once

#include <reht2/base/reader.hpp>

#include <filesystem>
#include <vector>

namespace reht2::adapters {
std::vector<std::uint8_t> read_file(const std::filesystem::path&, std::size_t limit);
using CanReplace = bool (*)(base::ByteView);
// Throws on failure. Only an existing, recognised save may be replaced.
void publish(const std::filesystem::path& data, const std::filesystem::path& output,
             base::ByteView bytes, CanReplace replace = nullptr, std::size_t replace_limit = 512);
} // namespace reht2::adapters
