#include <reht2/sim/company.hpp>

#include <algorithm>
#include <limits>
#include <utility>

namespace reht2::sim {
namespace {
constexpr Money maximum=std::numeric_limits<Money>::max();
}

std::optional<Money> Candidate::cost() const noexcept {
    if (!vehicle.trucker || vehicle.kind==model::VehicleKind::semitrailer ||
        !vehicle.price || fee<=0 || equipment<0 || cargo<0) return {};
    auto sum=static_cast<Money>(vehicle.price)*1000000;
    for (const auto value:{equipment,cargo,fee}) {
        if (value>maximum-sum) return {};
        sum+=value;
    }
    return sum;
}

bool Companies::add(DriverId id,Money cash,Candidate terms,Licences licences) {
    return id && accounts_.emplace(id,Account{cash,std::move(licences),std::move(terms)}).second;
}

const Account* Companies::find(DriverId id) const noexcept {
    const auto it=accounts_.find(id);
    return it==accounts_.end() ? nullptr : &it->second;
}

std::size_t Companies::employees(DriverId owner) const noexcept {
    std::size_t count=0;
    for (const auto& pair:accounts_) if (owner && pair.second.employer==owner) ++count;
    return count;
}

unsigned Companies::available_logo(unsigned reserved) const noexcept {
    bool used[9]{};
    for (const auto& pair:accounts_) used[pair.second.logo]=true;
    for (unsigned i=1;i<=8;++i) if (!used[i] && !(reserved & (1u<<i))) return i;
    return 0;
}

std::size_t Companies::expire(std::uint64_t tick) {
    std::size_t count=0;
    for (auto& pair:accounts_) count+=pair.second.licences.expire(tick);
    return count;
}

HireStatus Companies::hire(DriverId owner,DriverId worker,std::uint64_t tick,bool confirm,unsigned reserved_logo) {
    if (!confirm) return HireStatus::declined;
    if (!find(owner) || !find(worker)) return HireStatus::unknown;
    if (owner==worker) return HireStatus::self;
    auto& a=accounts_.at(owner);
    auto& b=accounts_.at(worker);
    if (a.employer || b.employer || employees(worker)) return HireStatus::busy;
    const auto cost=b.terms.cost();
    if (!cost || (b.terms.indexed && static_cast<std::uint64_t>(b.terms.fee)>
                  std::numeric_limits<std::uint64_t>::max()/period_mm)) return HireStatus::ineligible;
    a.licences.expire(tick);
    if (!a.licences.count()) return HireStatus::no_licence;
    if (a.cash<=*cost) return HireStatus::funds;
    if (b.cash>maximum-*cost) return HireStatus::overflow;
    const auto logo=a.logo ? a.logo : available_logo(reserved_logo);
    if (!logo) return HireStatus::no_logo;

    // All checks precede both sides of the transfer.
    a.licences.spend(tick);
    a.cash-=*cost;
    b.cash+=*cost;
    a.logo=logo;
    b.employer=owner;
    b.used_mm=0;
    if (b.terms.indexed) b.credit=static_cast<std::uint64_t>(b.terms.fee)*period_mm;
    return HireStatus::hired;
}

Release Companies::release(DriverId owner,DriverId worker,bool confirm,bool written_off) {
    if (!confirm) return {ReleaseStatus::declined};
    if (!owner || !find(owner) || !find(worker) || accounts_.at(worker).employer!=owner)
        return {ReleaseStatus::inactive};
    auto& employee=accounts_.at(worker);
    auto& firm=accounts_.at(owner);
    // The advance stays with the driver. Recover the financed assets,
    // transferring any shortfall to the firm, including outstanding debt.
    Money returned=0;
    if (!written_off) {
        const auto cost=employee.terms.cost();
        if (!cost) return {ReleaseStatus::inactive};
        returned=std::min(employee.cash,*cost-employee.terms.fee);
        if ((returned>0 && firm.cash>maximum-returned) ||
            (returned<0 && firm.cash<std::numeric_limits<Money>::min()-returned))
            return {ReleaseStatus::overflow};
        employee.cash-=returned;
        firm.cash+=returned;
    }
    employee.employer=0;
    employee.used_mm=0;
    employee.credit=0;
    if (!employees(owner)) firm.logo=0;
    return {ReleaseStatus::released,returned};
}

bool Companies::post(DriverId id,Money amount) {
    auto it=accounts_.find(id);
    if (it==accounts_.end()) return false;
    auto& cash=it->second.cash;
    if ((amount>0 && cash>maximum-amount) ||
        (amount<0 && cash<std::numeric_limits<Money>::min()-amount)) return false;
    cash+=amount;
    return true;
}

bool Companies::quote(DriverId id,Money advance) {
    if (!find(id) || advance<=0 || accounts_.at(id).employer) return false;
    auto& terms=accounts_.at(id).terms;
    terms.fee=advance;
    terms.indexed=true;
    return true;
}

WorkResult Companies::travel(DriverId worker,std::uint64_t distance,Money current,Money expense) {
    if (!find(worker)) return {WorkStatus::inactive};
    auto& employee=accounts_.at(worker);
    if (!employee.employer) return {WorkStatus::inactive};
    auto& firm=accounts_.at(employee.employer);
    const bool indexed=employee.terms.indexed;
    const auto fee=indexed ? current : employee.terms.fee;
    if (fee<=0 || expense<0) return {WorkStatus::inactive};
    const auto rate=static_cast<std::uint64_t>(fee);
    if (indexed && rate>std::numeric_limits<std::uint64_t>::max()/period_mm)
        return {WorkStatus::overflow};

    // Fixed test contracts use millimetres. Indexed contracts consume the
    // prepaid money at today's rate, keeping the sub-millimetre excess.
    const std::uint64_t unit=indexed ? rate : 1;
    const std::uint64_t left=indexed ? employee.credit : period_mm-employee.used_mm;
    const auto covered=left/unit;
    std::uint64_t due=0,credit=0;
    if (distance<=covered) credit=left-distance*unit;
    else {
        const auto extra=distance-covered-1;
        due=1+extra/period_mm;
        credit=(period_mm-1-extra%period_mm)*unit+left%unit;
    }
    const auto affordable=static_cast<std::uint64_t>(std::max(Money{0},firm.cash)/fee);
    const auto count=std::min(due,affordable);
    const auto paid=static_cast<Money>(count)*fee;
    if (employee.cash>maximum-paid) return {WorkStatus::overflow};
    const auto old=firm.cash;
    firm.cash-=paid;
    employee.cash+=paid;
    // The operating charge is billed to the owner only while employed.
    const auto charged=count==due ? expense : 0;
    if (!post(employee.employer,-charged)) {
        firm.cash=old;
        employee.cash-=paid;
        return {WorkStatus::overflow};
    }
    if (count<due || (charged && firm.cash<0)) {
        const auto result=release(employee.employer,worker);
        if (result.status!=ReleaseStatus::released) {
            firm.cash=old;
            employee.cash-=paid;
            return {WorkStatus::overflow};
        }
        return {WorkStatus::left,count,paid,result.returned,charged};
    }
    if (indexed) {
        if (due) employee.terms.fee=fee;
        employee.credit=credit;
        employee.used_mm=period_mm-static_cast<std::uint32_t>(std::min<std::uint64_t>(
            period_mm,credit/static_cast<std::uint64_t>(employee.terms.fee)));
    } else employee.used_mm=period_mm-static_cast<std::uint32_t>(credit);
    return {WorkStatus::active,count,paid,0,charged};
}

bool Companies::restore_competition(std::map<DriverId,Account> accounts) {
    unsigned used=0;
    for (const auto& pair:accounts) {
        const auto& a=pair.second;
        if (pair.first<2 || a.logo>8 || !a.terms.indexed || !a.terms.cost() ||
            a.used_mm>period_mm || a.terms.fee<=0 ||
            static_cast<std::uint64_t>(a.terms.fee)>std::numeric_limits<std::uint64_t>::max()/period_mm ||
            a.credit>static_cast<std::uint64_t>(a.terms.fee)*period_mm) return false;
        if (a.employer) {
            const auto boss=accounts.find(a.employer);
            if (boss==accounts.end() || boss->second.employer || !boss->second.logo || a.logo) return false;
        } else if (a.used_mm || a.credit) return false;
        if (a.logo) {
            if (used & (1u<<a.logo)) return false;
            used|=1u<<a.logo;
            if (std::none_of(accounts.begin(),accounts.end(),[&](const auto& row) {
                return row.second.employer==pair.first;
            })) return false;
        }
    }
    accounts_=std::move(accounts);
    return true;
}

bool Companies::settle_order(DriverId worker, Money amount) {
    const auto* employee=find(worker);
    if (!employee || !employee->employer) return false;
    return post(employee->employer,amount);
}

bool Companies::restore(DriverId owner,std::map<DriverId,Account> accounts) {
    if (!owner || !accounts.count(owner)) return false;
    bool employed=false;
    for (const auto& pair:accounts) {
        const auto& a=pair.second;
        if (!pair.first || a.used_mm>period_mm || (!a.employer && a.used_mm)) return false;
        if (pair.first==owner) {
            if (a.employer || a.logo>8) return false;
        } else {
            if (a.logo || (a.employer && (a.employer!=owner || !a.terms.cost()))) return false;
            if (a.employer) employed=true;
        }
    }
    if (employed!=(accounts.at(owner).logo!=0)) return false;
    // Keep references held by the session and HUD valid for surviving IDs.
    for (auto it=accounts_.begin();it!=accounts_.end();) {
        const auto replacement=accounts.find(it->first);
        if (replacement==accounts.end()) it=accounts_.erase(it);
        else {
            it->second=std::move(replacement->second);
            ++it;
        }
    }
    accounts_.merge(accounts);
    return true;
}

bool Companies::receive(DriverId owner,Money opening,Money balance,std::uint64_t now,
                        std::uint64_t licence_until,unsigned count) {
    if (!find(owner) || accounts_.at(owner).cash!=opening ||
        (licence_until && (licence_until<=now || !count || count>3))) return false;
    auto& a=accounts_.at(owner);
    expire(now);
    if (licence_until) for (unsigned i=0;i<count;++i) a.licences.grant(now,licence_until);
    a.cash=balance;
    return true;
}

} // namespace reht2::sim
