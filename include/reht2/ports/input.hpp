#pragma once

#include <cstdint>

namespace reht2::ports {

// One synthetic button per tick for the headless harness.
enum class Sample { released, pressed, end, invalid };

class IInput {
public:
    virtual ~IInput() = default;
    [[nodiscard]] virtual Sample sample(std::uint64_t tick) const noexcept = 0;
};

} // namespace reht2::ports
