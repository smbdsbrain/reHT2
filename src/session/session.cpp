#include <reht2/session/session.hpp>
#include <reht2/sim/step.hpp>

namespace reht2::session {

ports::Sample Session::advance(const ports::IInput& input) noexcept {
    const auto sample = input.sample(state_.tick);
    if (sample == ports::Sample::pressed || sample == ports::Sample::released) {
        sim::step(state_, {sample == ports::Sample::pressed});
    }
    return sample;
}

} // namespace reht2::session
