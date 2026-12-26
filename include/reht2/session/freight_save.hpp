#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/session/delivery.hpp>

namespace reht2::session {
// Recreate the run from its verified external inputs. No pointers, scenes,
// goods, player poses or computed receipts are accepted as input.
class FreightJournal {
public:
    static constexpr std::size_t limit=32+4ull*model::hz*model::max_seconds;
    static std::optional<FreightJournal> begin(const Delivery&);
    static std::optional<FreightJournal> read(base::ByteView);
    bool starts(const Delivery&) const;
    bool matches(const Delivery&) const;
    bool append(model::DepotAction,DriveKey,model::Turn);
    std::vector<std::uint8_t> save(const Delivery&) const;
    const auto& commands() const noexcept { return runs_; }
    std::uint32_t ticks() const noexcept { return ticks_; }
private:
    std::uint32_t ticks_=0,start_=0,finish_=0;
    bool train_=false;
    std::vector<PlayerCommand> runs_;
};

bool valid_freight_save(base::ByteView);
} // namespace reht2::session
