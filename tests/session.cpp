#include <reht2/adapters/memory.hpp>
#include <reht2/session/session.hpp>
#include "check.hpp"

using reht2::adapters::MemoryInput;
using reht2::ports::Sample;
using reht2::session::Session;

namespace {

void check_state(const Session& session, std::uint64_t ticks, std::uint64_t held,
                 std::uint64_t presses, std::uint32_t rng, bool pressed) {
    const auto& s = session.state();
    CHECK(s.tick == ticks && s.held_ticks == held && s.presses == presses);
    CHECK(s.rng == rng && s.pressed == pressed);
}

void independent_sessions() {
    const MemoryInput a("01100110");
    const MemoryInput b("10110");
    constexpr std::uint32_t sequence[]{1013904223u, 1196435762u, 3519870697u, 2868466484u, 1649599747u};
    for (unsigned round = 0; round < 100; ++round) {
        Session second(0);
        {
            Session first(1);
            check_state(first, 0, 0, 0, 1, false);
            check_state(second, 0, 0, 0, 0, false);
            for (unsigned i = 0; i < 8; ++i) {
                const auto sample = first.advance(a);
                CHECK(sample == Sample::released || sample == Sample::pressed);
                if (i < 3) {
                    const auto other = second.advance(b);
                    CHECK(other == (i == 1 ? Sample::released : Sample::pressed));
                    CHECK(second.state().rng == sequence[i]);
                }
            }
            CHECK(first.advance(a) == Sample::end);
            check_state(first, 8, 4, 2, 2388811721u, false);
        }
        check_state(second, 3, 2, 2, sequence[2], true);
        CHECK(second.advance(b) == Sample::pressed);
        check_state(second, 4, 3, 2, sequence[3], true);
        CHECK(second.advance(b) == Sample::released);
        CHECK(second.advance(b) == Sample::end);
        check_state(second, 5, 3, 2, sequence[4], false);
    }
}

void input_boundaries() {
    Session session(UINT32_MAX);
    CHECK(session.advance(MemoryInput("")) == Sample::end);
    check_state(session, 0, 0, 0, UINT32_MAX, false);
    const MemoryInput bad("1x");
    CHECK(session.advance(bad) == Sample::pressed);
    CHECK(session.advance(bad) == Sample::invalid);
    CHECK(session.advance(bad) == Sample::invalid);
    check_state(session, 1, 1, 1, 1012239698u, true);
    CHECK(session.advance(MemoryInput("10")) == Sample::released);
    CHECK(session.state().tick == 2);
}

} // namespace

int main() {
    independent_sessions();
    input_boundaries();
}
