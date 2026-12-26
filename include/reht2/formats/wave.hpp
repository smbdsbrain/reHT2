#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <vector>

namespace reht2::formats {

struct Wave {
    std::uint32_t rate;
    std::vector<std::int16_t> mono;
};

[[nodiscard]] base::Result<Wave> parse_wave(const std::string& path, base::ByteView bytes);
// Read the leading RES file tables until every requested label has been found.
[[nodiscard]] base::Result<std::vector<Wave>> select_waves(const std::string& path,
    base::ByteView prefix, const std::vector<std::string>& labels);

} // namespace reht2::formats
