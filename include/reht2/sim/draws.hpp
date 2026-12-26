#pragma once
#include <array>
#include <cstdint>

namespace reht2::sim {
// Seeded independently for reproducible world, selection and prize tests.
class WorldDraws {
public:
    explicit WorldDraws(std::uint32_t seed) noexcept;
    std::uint32_t next() noexcept;
private:
    std::array<std::uint32_t,55> state{};
    unsigned i=0;
};
} // namespace reht2::sim
