#include <reht2/assets/parking.hpp>

#include <algorithm>
#include <string_view>

namespace reht2::assets {
namespace {
bool begins(std::string_view text,std::string_view prefix) {
    return text.size()>prefix.size() && text.substr(0,prefix.size())==prefix;
}
} // namespace

model::ParkingSites parking_sites(const Catalog& data) {
    using Kind=model::SiteKind;
    model::ParkingSites out;
    std::uint32_t node=0;
    for (const auto& map:data.maps) for (const auto& room:map.way.rooms) {
        for (const auto& n:room.nodes) {
            const auto id=node++;
            auto name=n.name;
            for (auto& c:name) if (c>='A' && c<='Z') c=static_cast<char>(c+'a'-'A');
            constexpr std::string_view prefix="node_car_";
            if (begins(name,prefix)) {
                const auto digits=std::string_view(name).substr(prefix.size());
                if (digits.size()!=4 || digits.find_first_not_of("0123456789")!=digits.npos) continue;
                const auto district=static_cast<unsigned>((digits[0]-'0')*10+digits[1]-'0');
                out.push_back({id,Kind::market,district,n.position,n.flag==0});
            } else if (begins(name,"old_car_")) out.push_back({id,Kind::used,0,n.position,true});
            else if (begins(name,"hidden_car_")) out.push_back({id,Kind::hidden,0,n.position,true});
            else if (begins(name,"node_stolen_")) out.push_back({id,Kind::stolen,0,n.position,true});
        }
    }
    return out;
}
} // namespace reht2::assets
