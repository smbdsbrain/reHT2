#include <reht2/sim/draws.hpp>

namespace reht2::sim {
WorldDraws::WorldDraws(std::uint32_t seed) noexcept {
    // Lagged subtraction modulo 2^32. The desk sampler has a separate instance.
    state.back()=seed;
    std::uint32_t value=1;
    for (unsigned j=0;j<54;++j) {
        state[(21*j)%55]=value;
        const auto next_value=seed-value;
        seed=value;
        value=next_value;
    }
    for (unsigned pass=0;pass<4;++pass)
        for (unsigned j=0;j<55;++j) state[j]-=state[(j+31)%55];
}
std::uint32_t WorldDraws::next() noexcept {
    i=(i+1)%55;
    return state[i]-=state[(i+31)%55];
}

} // namespace reht2::sim
