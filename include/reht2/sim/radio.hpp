#pragma once

#include <reht2/model/delivery.hpp>
#include <array>
#include <optional>

namespace reht2::sim {

enum class Channel { police, mafia, rival, dealer, driver };
enum class RadioMode { off, tuning, talking, catalog };
enum class RadioKey { toggle, next, previous, call, back, order, scan, yield, dump, confirm, help, waive, escort, detain, truce, attack, target };
enum class Reception { ok, empty, lost, unavailable, refused, funds };
struct RadioPeer {
    std::uint32_t id;
    Channel channel;
    model::Location position;
    std::uint32_t revision=0; // identity of the current offer
};
struct Signal {
    std::uint32_t id;
    Channel channel;
    std::uint32_t revision;
    double metres;
    bool same(const Signal& other) const noexcept {
        return id==other.id && channel==other.channel && revision==other.revision;
    }
};

class Radio {
public:
    static constexpr double range=100.;
    static constexpr std::size_t channels=5;
    using Peers=std::vector<RadioPeer>;
    Reception press(RadioKey key,std::uint32_t self,const model::Location& position,const Peers& peers);
    auto mode() const noexcept { return mode_; }
    const auto& stations() const noexcept { return stations_; }
    const auto& selected() const noexcept { return selected_; }
    static bool in_range(const model::Location& a,const model::Location& b) noexcept;
    std::size_t count() const noexcept;
private:
    RadioMode mode_=RadioMode::off;
    std::array<std::optional<Signal>,channels> stations_{};
    std::optional<Signal> selected_;
    void move(bool next);
    bool tune(std::uint32_t self,const model::Location& position,const Peers& peers);
};
} // namespace reht2::sim
