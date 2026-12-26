#pragma once
#include <reht2/session/trip.hpp>
#include <reht2/session/delivery.hpp>
#include <variant>

namespace reht2::session {
struct Rescue {};
using RoadKey=std::variant<Rescue,sim::RadioKey,sim::ShopKey>;
std::optional<RoadKey> road_key(std::string_view) noexcept;
std::string road_name(const RoadKey&);

// The pilot follows the same two-metre path as on a normal freight run.
// Change only its approach, leaving the billed itinerary untouched.
struct ServiceStop {
    std::size_t at=0,site=0;
    sim::ShopKey key;
};
std::optional<ServiceStop> approach(model::Trail&,const model::Stations&,std::string_view node,sim::ShopKey);

struct RoadReply {
    std::uint32_t tick=0;
    RoadKey key;
    std::string_view result;
    std::uint32_t peer=0;
    std::int64_t quote=0,debit=0;
    bool moved=false;
};
enum class Key : unsigned;
enum class RoadButton { plus,minus,select,back };
class RoadDesk {
public:
    static constexpr std::size_t limit=4096;
    // Commands execute at the current tick boundary. A stopped service menu
    // freezes the clock. Pumping is ordinary race time.
    bool press(Delivery&,Trip&,const RoadKey&);
    std::optional<RoadKey> button(const Delivery&,RoadButton,bool repeated=false) noexcept;
    std::optional<RoadKey> shortcut(const Delivery&,Key) noexcept;
    unsigned option() const noexcept { return option_; }
    static bool ordering(const Delivery&) noexcept;
    static std::int64_t quote(const Delivery&) noexcept;
    const auto& log() const noexcept { return log_; }
private:
    unsigned option_=0;
    std::vector<RoadReply> log_;
};
} // namespace reht2::session
