#pragma once

#include <cstddef>
#include <cstdint>
#include <memory_resource>
#include <vector>

namespace reht2::ports {

enum class IoError { none, invalid_range, short_read, too_large, out_of_memory };

struct Transfer {
    std::size_t count;
    IoError error;
};

// One open resource. size() is the advertised length, even if a read is short.
class IByteSource {
public:
    virtual ~IByteSource() = default;
    [[nodiscard]] virtual std::uint64_t size() const noexcept = 0;
    [[nodiscard]] virtual Transfer read_at(std::uint64_t offset, std::uint8_t* dst,
                                           std::size_t length) const noexcept = 0;
};

using ByteBuffer = std::pmr::vector<std::uint8_t>;

// Publish only complete reads. The caller chooses the byte budget and allocator.
[[nodiscard]] IoError read_all(const IByteSource& source, std::size_t limit,
                               ByteBuffer& output) noexcept;

} // namespace reht2::ports
