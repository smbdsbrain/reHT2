#include <reht2/ports/source.hpp>

#include <new>

namespace reht2::ports {

IoError read_all(const IByteSource& source, std::size_t limit, ByteBuffer& output) noexcept {
    const auto length = source.size();
    if (length > limit || length > output.max_size()) {
        return IoError::too_large;
    }

    try {
        // Debug STL implementations may allocate iterator metadata at construction.
        ByteBuffer pending(static_cast<std::size_t>(length), output.get_allocator());
        if (!pending.empty()) {
            const auto result = source.read_at(0, pending.data(), pending.size());
            if (result.error != IoError::none) {
                return result.error;
            }
            if (result.count != pending.size()) {
                return IoError::short_read;
            }
        }
        output.swap(pending);
    } catch (const std::bad_alloc&) {
        return IoError::out_of_memory;
    }
    return IoError::none;
}

} // namespace reht2::ports
