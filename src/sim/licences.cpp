#include <reht2/sim/licences.hpp>
#include <reht2/sim/draws.hpp>
#include <reht2/model/delivery.hpp>

#include <algorithm>

namespace reht2::sim {
bool Licences::grant(Tick now, Tick until) {
    if (until<=now) return false;
    expire(now);
    ends_.insert(std::upper_bound(ends_.begin(),ends_.end(),until),until);
    return true;
}

std::size_t Licences::expire(Tick now) {
    const auto n=ends_.size();
    ends_.erase(ends_.begin(),std::lower_bound(ends_.begin(),ends_.end(),now));
    return n-ends_.size();
}

Licences::Deadline Licences::spend(Tick now) {
    expire(now);
    if (ends_.empty()) return {};
    const auto used=ends_.front();
    ends_.erase(ends_.begin());
    return used;
}

Licences::Deadline Licences::first() const noexcept {
    return ends_.empty() ? Deadline{} : Deadline{ends_.front()};
}

Licences::Deadline Licences::last() const noexcept {
    return ends_.empty() ? Deadline{} : Deadline{ends_.back()};
}

std::uint32_t delivery_term(std::uint32_t seed) noexcept {
    WorldDraws draws(seed);
    return (360u+draws.next()%360u)*model::hz;
}

} // namespace reht2::sim
