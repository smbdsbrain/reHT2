#include <reht2/adapters/memory.hpp>

#include <algorithm>
#include <cstring>

namespace reht2::adapters {

ports::Transfer MemorySource::read_at(std::uint64_t offset, std::uint8_t* dst,
                                      std::size_t length) const noexcept {
    using ports::IoError;
    if (offset > bytes_.size || (!dst && length) || (!bytes_.data && bytes_.size)) {
        return {0, IoError::invalid_range};
    }
    const auto start = static_cast<std::size_t>(offset);
    const auto count = std::min(length, bytes_.size - start);
    if (count != 0) {
        std::memmove(dst, bytes_.data + start, count);
    }
    return {count, count == length ? IoError::none : IoError::short_read};
}

ports::Sample MemoryInput::sample(std::uint64_t tick) const noexcept {
    using ports::Sample;
    if (tick >= buttons_.size()) {
        return Sample::end;
    }
    switch (buttons_[static_cast<std::size_t>(tick)]) {
    case '0': return Sample::released;
    case '1': return Sample::pressed;
    default: return Sample::invalid;
    }
}

} // namespace reht2::adapters
