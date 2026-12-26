#pragma once

#include <reht2/base/reader.hpp>

#include <string>
#include <vector>

namespace reht2::session::detail {
// FNV-1a for accidental corruption only.
inline std::uint32_t checksum(base::ByteView bytes) {
    std::uint32_t n=2166136261u;
    for (std::size_t i=0;i<bytes.size;++i) n = (n^bytes.data[i])*16777619u;
    return n;
}
struct Writer {
    std::vector<std::uint8_t> bytes;
    void u32(std::uint32_t n) {
        for (int i=0;i<4;++i,n>>=8) bytes.push_back(static_cast<std::uint8_t>(n));
    }
    void u64(std::uint64_t n) { u32(static_cast<std::uint32_t>(n)); u32(static_cast<std::uint32_t>(n>>32)); }
    void string(const std::string& text) {
        u32(static_cast<std::uint32_t>(text.size()));
        bytes.insert(bytes.end(),text.begin(),text.end());
    }
};
} // namespace reht2::session::detail
