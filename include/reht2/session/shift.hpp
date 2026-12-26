#pragma once
#include <reht2/session/employment.hpp>

namespace reht2::session {
// A shift is a sequence of fully settled contracts for one owner-driver.
// The active receipt is transient. Only the ledger crosses a company save.
struct Receipt {
    std::string from,to,reason;
    unsigned ticks=0;
    sim::Money opening=0,freight=0,expenses=0,balance=0;
    sim::Condition truck;
    unsigned place=0;
    bool paid=false;
};

class Shift {
public:
    static std::optional<Shift> begin(Employment,unsigned slot);
    const auto& company() const noexcept { return company_; }
    const auto& receipts() const noexcept { return receipts_; }
    sim::Money cash() const noexcept { return company_.roster().find(Employment::player)->cash; }
    bool ready() const noexcept;
    bool open(const Delivery&);
    bool close(const Delivery&);
    bool active() const noexcept { return active_; }
    static bool connects(std::string_view receiver,std::string_view pickup) noexcept;
private:
    explicit Shift(Employment game):company_(std::move(game)) {}
    Employment company_;
    std::vector<Receipt> receipts_;
    bool active_=false;
    std::string from_,to_,product_;
    unsigned seed_=0;
    bool same(const Delivery&) const;
};
} // namespace reht2::session
