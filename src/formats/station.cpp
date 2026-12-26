#include <reht2/formats/station.hpp>
#include <reht2/formats/detail/table.hpp>

#include <algorithm>
#include <charconv>
#include <set>

namespace reht2::formats {
namespace {
constexpr std::array<std::string_view,19> names{
    "PR_FORCED_ENGINE","PR_OIL_ADDITIVE","PR_ABS","PR_ADJUSTABLE_SUSPENSION","PR_BRAKES",
    "PR_ENGINE_BRAKE","PR_REINFORCED_CHASSIS","PR_BULETPROOF_GLASS","PR_NAVIGATOR","PR_TIRES",
    "PR_CARGO_SCANNER","PR_HORN","PR_FIRE_PROTECTION","PR_EXTRA_TANK","PR_FUEL","PR_ANTI_RADAR",
    "PR_STEALTH_BODY_PAINT","PR_HEADLIGHT_PROTECTION","PR_AIR_FILTER_SNORKEL"};

class Shop : private detail::Table {
    template<class T> T integer() {
        const auto text=token();
        T value=0;
        const auto end=text.data()+text.size();
        const auto r=std::from_chars(text.data(),end,value);
        if (r.ec!=std::errc{} || r.ptr!=end) fail("invalid_number");
        return value;
    }
    unsigned price() {
        expect('(');
        expect('"');
        const auto start=pos_;
        while (pos_<text_.size() && text_[pos_]!='"') {
            if (pos_-start>=256 || static_cast<unsigned char>(text_[pos_])<32) fail("bad_caption");
            ++pos_;
        }
        expect('"');
        const auto value=integer<unsigned>();
        if (value>1000000) fail("invalid_price");
        expect(')');
        return value;
    }
    void end() {
        expect(')');
        if (text_.find_first_not_of(" \t\r\n",pos_)!=text_.npos) fail("trailing_data");
    }
public:
    Shop(const std::string& path,std::string_view text):Table(path,text,"shop") {}
    ResourcePrices prices() {
        ResourcePrices result;
        std::set<std::string> seen;
        for (;;) {
            if (peek()!=';') break;
            pos_=text_.find('\n',pos_);
            if (pos_==text_.npos) fail("empty");
        }
        expect('(');
        while (peek()!=')') {
            expect('(');
            const auto key=identifier();
            const auto i=std::find(names.begin(),names.end(),key);
            if (i==names.end() || !seen.insert(key).second) fail("invalid_resource");
            if (price()!=0) fail("nonzero_standard");
            result.first[static_cast<std::size_t>(i-names.begin())]=price();
            if (key=="PR_TIRES") result.tyres_second=price();
            expect(')');
        }
        end();
        if (seen.size()!=names.size()) fail("incomplete_catalog");
        return result;
    }
    StationStock stock() {
        StationStock result;
        expect('(');
        if (token()!="RHTS1") fail("wrong_stock_version");
        result.edition=integer<std::uint64_t>();
        std::set<std::string> seen;
        while (peek()!=')') {
            expect('(');
            std::string name(token());
            if (seen.size()>=256 || name.size()>32 ||
                name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=name.npos ||
                !seen.insert(name).second) fail("bad_node");
            const auto number=integer<unsigned>(),mask=integer<unsigned>();
            if (number>65535 || mask>=(1u<<19)) fail("bad_offer");
            result.shops.push_back({name,number,mask});
            expect(')');
        }
        end();
        if (seen.empty()) fail("empty_stock");
        return result;
    }
};

template<class T> base::Result<T> parse(const std::string& path,base::ByteView bytes,T (Shop::*read)()) {
    if (!bytes.data || !bytes.size || bytes.size>shop_limit) return base::Diagnostic{path,0,"shop","invalid_buffer"};
    try {
        Shop table(path,{reinterpret_cast<const char*>(bytes.data),bytes.size});
        return (table.*read)();
    } catch (const base::Diagnostic& error) { return error; }
}
} // namespace

base::Result<ResourcePrices> parse_shop(const std::string& path,base::ByteView data) {
    return parse(path,data,&Shop::prices);
}
base::Result<StationStock> parse_stock(const std::string& path,base::ByteView data) {
    return parse(path,data,&Shop::stock);
}
} // namespace reht2::formats
