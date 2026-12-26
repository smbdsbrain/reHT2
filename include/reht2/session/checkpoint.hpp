#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/session/delivery.hpp>

namespace reht2::session {

using Checkpoint = std::vector<std::uint8_t>;
inline constexpr std::size_t checkpoint_limit = 512;

struct Resume {
    model::Order order;
    std::uint64_t dataset, edition;
    std::uint32_t tick;
};

[[nodiscard]] Checkpoint checkpoint(const Delivery&);
[[nodiscard]] base::Result<Resume> read_checkpoint(base::ByteView);
// Replay into an unpublished session. Accept only the complete canonical snapshot.
[[nodiscard]] base::Result<Delivery> restore(const Checkpoint&, model::Itinerary, model::VehicleSpec);

} // namespace reht2::session
