#include <reht2/session/station.hpp>

#include <charconv>

namespace reht2::session {
std::optional<sim::ShopKey> shop_key(std::string_view command) noexcept {
    using A=sim::ShopAction;
    using K=sim::ShopKey;
    if (command=="Open") return K{A::open};
    if (command=="Full") return K{A::target,100};
    if (command=="Pay") return K{A::pay};
    if (command=="All") return K{A::all_options};
    if (command=="AllRepairs") return K{A::all_repairs};
    if (command=="Cancel") return K{A::cancel};
    const auto space=command.find(' ');
    if (space==command.npos) return {};
    unsigned value=0;
    const auto end=command.data()+command.size();
    const auto r=std::from_chars(command.data()+space+1,end,value);
    if (r.ec!=std::errc{} || r.ptr!=end) return {};
    const auto key=command.substr(0,space);
    if (key=="Level" && value<=100) return K{A::target,value};
    if (key=="Option" && value<19) return K{A::option,value};
    if (key=="Repair" && value<7) return K{A::repair,value};
    if (key=="Wait" && value && value<=24000000) return K{A::wait,value};
    return {};
}
} // namespace reht2::session
