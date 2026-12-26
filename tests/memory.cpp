#include <reht2/adapters/memory.hpp>
#include "check.hpp"

using reht2::adapters::MemorySource;
using namespace reht2::ports;

namespace {

// Report a stale length or an incomplete transfer without allocating a large file.
class Incomplete final : public IByteSource {
public:
    explicit Incomplete(std::uint64_t advertised) : length_(advertised) {}
    std::uint64_t size() const noexcept override { return length_; }
    Transfer read_at(std::uint64_t, std::uint8_t*, std::size_t) const noexcept override {
        return {0, IoError::none};
    }
private:
    std::uint64_t length_;
};

void read_ranges() {
    const std::uint8_t data[]{0x11, 0x22, 0x33};
    const MemorySource file({data, sizeof(data)});
    std::uint8_t dst[3]{0, 0, 0xaa};
    const auto partial = file.read_at(1, dst, 3);
    CHECK(partial.error == IoError::short_read && partial.count == 2);
    CHECK(dst[0] == 0x22 && dst[1] == 0x33 && dst[2] == 0xaa);
    CHECK(file.read_at(3, dst, 1).error == IoError::short_read);
    CHECK(file.read_at(3, nullptr, 0).error == IoError::none);
    CHECK(file.read_at(0, nullptr, 1).error == IoError::invalid_range);
    CHECK(file.read_at(UINT64_MAX, dst, 1).error == IoError::invalid_range);
    CHECK(file.read_at(0x100000001ULL, dst, 1).error == IoError::invalid_range);
    CHECK(file.read_at(4, dst, 0).error == IoError::invalid_range);
}

void transactional_read() {
    const std::uint8_t data[]{0x34, 0x12};
    const MemorySource file({data, sizeof(data)});
    ByteBuffer output{0xff};
    CHECK(read_all(file, 1, output) == IoError::too_large);
    CHECK(read_all(Incomplete(UINT64_MAX), SIZE_MAX, output) == IoError::too_large);
    CHECK(read_all(Incomplete(3), 3, output) == IoError::short_read);
    CHECK(read_all(MemorySource({nullptr, 2}), 2, output) == IoError::invalid_range);
    CHECK(output.size() == 1 && output[0] == 0xff);

    // Leave room for debug iterators and existing data, but not the new buffer.
    std::uint8_t storage[1024]{};
    std::pmr::monotonic_buffer_resource pool(storage, sizeof(storage), std::pmr::null_memory_resource());
    ByteBuffer limited(&pool);
    limited.push_back(0x55);
    CHECK(read_all(Incomplete(4096), 4096, limited) == IoError::out_of_memory);
    CHECK(limited.size() == 1 && limited[0] == 0x55);

    CHECK(read_all(file, 2, output) == IoError::none);
    reht2::base::Reader reader({output.data(), output.size()});
    CHECK(reader.u16_le() == 0x1234);
    CHECK(read_all(MemorySource({}), 0, output) == IoError::none);
    CHECK(output.empty());
}

} // namespace

int main() {
    read_ranges();
    transactional_read();
}
