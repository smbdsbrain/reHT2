#include <reht2/session/profile_book.hpp>
#include <reht2/session/detail/record.hpp>

#include <algorithm>
#include <limits>
#include <set>

namespace reht2::session {
namespace {
constexpr std::uint32_t signature=0x42544852; // RHTB
constexpr auto last=std::numeric_limits<std::uint64_t>::max();

bool name_valid(const std::string& text) {
    if (text.empty() || text.front()==' ' || text.back()==' ') return false;
    unsigned chars=0;
    for (std::size_t i=0;i<text.size();) {
        const auto lead=static_cast<unsigned char>(text[i++]);
        if (++chars>ProfileBook::max_chars || lead<32 || lead==127) return false;
        if (lead<128) continue;
        if (lead<0xc2 || lead>0xf4) return false;
        const unsigned n=lead<0xe0 ? 1 : lead<0xf0 ? 2 : 3;
        if (text.size()-i<n) return false;
        unsigned cp=lead & (0x3fu>>n);
        for (unsigned j=0;j<n;++j) {
            const auto part=static_cast<unsigned char>(text[i++]);
            if ((part&0xc0)!=0x80) return false;
            cp=(cp<<6)|(part&63u);
        }
        if (cp<160 || (n==2 && cp<0x800) || (n==3 && cp<0x10000) ||
            (cp>=0xd800 && cp<=0xdfff) || cp>0x10ffff) return false;
    }
    return true;
}
bool read_name(base::Reader& r,std::string& out,bool empty=false) {
    const auto n=r.u32_le();
    if (!n || *n>4*ProfileBook::max_chars) return false;
    if (!*n) { out.clear(); return empty; }
    const auto b=r.bytes(*n);
    if (!b) return false;
    out.assign(reinterpret_cast<const char*>(b->data),b->size);
    return name_valid(out);
}
std::size_t bytes(const ProfileBook::Snapshot& slot) {
    return 16+slot.name.size()+slot.data.size();
}
} // namespace

bool DriverOptions::valid() const noexcept {
    return emblem<=255 && portrait<=255 &&
           std::all_of(levels.begin(),levels.end(),[](auto n){return n<=100;});
}
bool ProfileBook::accepts(CompanyInputs k) const noexcept {
    return inputs_.dataset==k.dataset && inputs_.edition==k.edition &&
           inputs_.vehicles==k.vehicles && inputs_.goods==k.goods;
}
const ProfileBook::Profile* ProfileBook::current() const noexcept {
    const auto it=profiles_.find(active_);
    return it==profiles_.end() ? nullptr : &it->second;
}
bool ProfileBook::add(const std::string& name) {
    if (screen_!=Screen::road || !name_valid(name) || profiles_.size()>=max_drivers ||
        size()+36+2*name.size()-active_.size()>limit || !profiles_.try_emplace(name).second) return false;
    active_=name;
    return true;
}
bool ProfileBook::select(const std::string& name) {
    if (screen_!=Screen::road || !profiles_.count(name) || size()-active_.size()+name.size()>limit) return false;
    active_=name;
    return true;
}
bool ProfileBook::erase(const std::string& name,bool confirm) {
    if (screen_!=Screen::road || !confirm || !profiles_.count(name)) return false;
    const auto selected=active_==name;
    profiles_.erase(name);
    if (selected) active_=profiles_.empty() ? std::string{} : profiles_.begin()->first;
    return true;
}
bool ProfileBook::configure(DriverOptions prefs,bool confirm) {
    if (screen_!=Screen::road || !confirm || !current() || !prefs.valid()) return false;
    profiles_.at(active_).options=prefs;
    return true;
}
const ProfileBook::Snapshot* ProfileBook::lookup(const std::string& name) const {
    if (const auto* p=current()) for (const auto& s:p->named) if (s.name==name) return &s;
    return nullptr;
}
const ProfileBook::Snapshot* ProfileBook::quick() const {
    const auto* p=current();
    return p && p->quick ? &*p->quick : nullptr;
}
bool ProfileBook::ask(ExitTarget target) {
    if (screen_!=Screen::road || !current() || target>ExitTarget::desktop) return false;
    after_save_=target==ExitTarget::menu ? Screen::menu : Screen::desktop;
    screen_=Screen::prompt;
    return true;
}
bool ProfileBook::answer(ExitChoice choice) {
    if (choice==ExitChoice::cancel && (screen_==Screen::prompt || screen_==Screen::slots)) {
        screen_=Screen::road;
        return true;
    }
    if (screen_!=Screen::prompt || (choice!=ExitChoice::save && choice!=ExitChoice::discard)) return false;
    screen_=choice==ExitChoice::save ? Screen::slots : after_save_;
    return true;
}

StoreResult ProfileBook::save(const std::string& name,const Employment& game,bool replace) {
    return store(name,game,replace,false);
}
StoreResult ProfileBook::quick_save(const Employment& game) { return store({},game,true,true); }
StoreResult ProfileBook::store(const std::string& name,const Employment& game,bool replace,bool fast) {
    if (!current() || (!fast && !name_valid(name)) ||
        (screen_!=Screen::road && screen_!=Screen::slots)) return StoreResult::invalid;
    auto& p=profiles_.at(active_);
    const auto* prior=fast ? quick() : lookup(name);
    if (prior && !replace) return StoreResult::occupied;
    if ((!prior && !fast && p.named.size()>=max_slots) || sequence_==last) return StoreResult::full;
    Snapshot next{name,sequence_+1,game.save(inputs_)};
    if (next.data.empty() || size()-(prior ? bytes(*prior) : 0)+bytes(next)>limit) return StoreResult::full;
    if (fast) p.quick=std::move(next);
    else {
        if (prior) p.named.erase(p.named.begin()+(prior-p.named.data()));
        p.named.insert(p.named.begin(),std::move(next));
    }
    ++sequence_;
    if (screen_==Screen::slots) screen_=after_save_;
    return StoreResult::saved;
}

std::size_t ProfileBook::size() const noexcept {
    std::size_t n=60+active_.size();
    for (const auto& row:profiles_) {
        n+=36+row.first.size();
        if (row.second.quick) n+=bytes(*row.second.quick);
        for (const auto& slot:row.second.named) n+=bytes(slot);
    }
    return n;
}
ProfileBook::Bytes ProfileBook::encode() const {
    const auto length=size();
    if (length>limit) return {};
    detail::Writer w;
    w.bytes.reserve(length);
    w.u32(signature); w.u32(1);
    for (auto k:{inputs_.dataset,inputs_.edition,inputs_.vehicles,inputs_.goods,sequence_}) w.u64(k);
    w.string(active_); w.u32(static_cast<unsigned>(profiles_.size()));
    const auto put=[&](const Snapshot& s) {
        w.string(s.name); w.u64(s.sequence); w.u32(static_cast<unsigned>(s.data.size()));
        w.bytes.insert(w.bytes.end(),s.data.begin(),s.data.end());
    };
    for (const auto& row:profiles_) {
        const auto& p=row.second;
        w.string(row.first);
        w.u32(p.options.emblem); w.u32(p.options.portrait);
        for (auto n:p.options.levels) w.u32(n);
        w.u32(static_cast<unsigned>(p.named.size())); w.u32(p.quick ? 1 : 0);
        if (p.quick) put(*p.quick);
        for (const auto& slot:p.named) put(slot);
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return w.bytes.size()==length ? std::move(w.bytes) : Bytes{};
}

std::optional<ProfileBook> ProfileBook::decode(base::ByteView b) {
    if (!b.data || b.size<60 || b.size>limit) return {};
    const base::ByteView payload{b.data,b.size-4};
    base::Reader r(payload);
    if (r.u32_le()!=signature || r.u32_le()!=1u ||
        detail::checksum(payload)!=base::Reader({b.data+payload.size,4}).u32_le()) return {};
    ProfileBook book({*r.u64_le(),*r.u64_le(),*r.u64_le(),*r.u64_le()});
    book.sequence_=*r.u64_le();
    if (!read_name(r,book.active_,true)) return {};
    const auto count=r.u32_le();
    if (!count || *count>max_drivers || (!*count)!=book.active_.empty()) return {};
    std::set<std::uint64_t> seen;
    std::string previous;
    for (unsigned i=0;i<*count;++i) {
        std::string name;
        if (!read_name(r,name) || name<=previous || r.remaining()<32) return {};
        previous=name;
        auto& p=book.profiles_[name];
        p.options.emblem=*r.u32_le(); p.options.portrait=*r.u32_le();
        for (auto& level:p.options.levels) level=*r.u32_le();
        const auto ordinary=*r.u32_le(),fast=*r.u32_le();
        if (!p.options.valid() || ordinary>max_slots || fast>1) return {};
        std::set<std::string> names;
        for (unsigned j=0;j<ordinary+fast;++j) {
            const bool quick=fast && !j;
            Snapshot s;
            if (!read_name(r,s.name,quick) || quick!=s.name.empty() ||
                !names.insert(s.name).second || r.remaining()<12) return {};
            s.sequence=*r.u64_le();
            if (!s.sequence || s.sequence>book.sequence_ || !seen.insert(s.sequence).second ||
                (!p.named.empty() && s.sequence>=p.named.back().sequence)) return {};
            const auto length=*r.u32_le();
            if (length>company_limit) return {};
            const auto data=r.bytes(length);
            if (!data || !valid_company_file(*data)) return {};
            s.data.assign(data->data,data->data+data->size);
            if (quick) p.quick=std::move(s);
            else p.named.push_back(std::move(s));
        }
    }
    if (r.remaining() || (*count && !book.current())) return {};
    return book;
}
} // namespace reht2::session
