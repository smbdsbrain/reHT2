#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace reht2::sim {

// Absolute deadlines in simulation ticks. The issuing event and HUD may
// share the same tick as a purchase. A licence is still valid at its end.
class Licences {
public:
    using Tick = std::uint64_t;
    using Deadline = std::optional<Tick>;
    bool grant(Tick now, Tick until);
    std::size_t expire(Tick now);
    Deadline spend(Tick now);
    Deadline first() const noexcept;
    Deadline last() const noexcept;
    std::size_t count() const noexcept { return ends_.size(); }
    const auto& deadlines() const noexcept { return ends_; }
private:
    std::vector<Tick> ends_;
};

// A delivery and a circuit finish use the same career counter. For
// victories n>=1, min(3,floor(sqrt(n+1))) changes at 3 and 8.
inline constexpr unsigned win_limit=0x7fffffffu;
inline constexpr unsigned victory_grants(unsigned wins) noexcept {
    return wins>=8 ? 3u : wins>=3 ? 2u : wins ? 1u : 0u;
}
// Draw from a stream separate from traffic and the grid.
std::uint32_t delivery_term(std::uint32_t seed) noexcept;

} // namespace reht2::sim
