#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <vector>

namespace reht2::formats {
struct DealerName {
    std::string key, label;
    std::size_t offset;
};
inline constexpr std::size_t dealers_limit=1024*1024;
[[nodiscard]] base::Result<std::vector<DealerName>> parse_dealers(
    const std::string& path,base::ByteView bytes);
} // namespace reht2::formats
