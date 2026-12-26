#include <reht2/formats/ini.hpp>
#include <string_view>

namespace reht2::formats {
namespace {
std::string_view trim(std::string_view s) {
    constexpr auto blanks=" \t\r";
    const auto left=s.find_first_not_of(blanks);
    if (left==s.npos) return {};
    return s.substr(left,s.find_last_not_of(blanks)-left+1);
}
std::string canonical(std::string_view s) {
    std::string name(s);
    for (auto& ch:name) if (ch>='A' && ch<='Z') ch=static_cast<char>(ch+'a'-'A');
    return name;
}
}

base::Result<Ini> parse_ini(const std::string& path,base::ByteView bytes) {
    if (!bytes.data || !bytes.size || bytes.size>ini_limit) return base::Diagnostic{path,0,"ini","invalid_size"};
    const std::string_view text(reinterpret_cast<const char*>(bytes.data),bytes.size);
    if (const auto i=text.find('\0');i!=text.npos) return base::Diagnostic{path,i,"ini","embedded_zero"};
    Ini ini;
    Section* out=nullptr;
    unsigned count=0;
    for (std::size_t first=0;first<text.size();) {
        auto end=text.find('\n',first);
        if (end==text.npos) end=text.size();
        auto row=text.substr(first,end-first);
        const auto at=first;
        first=end+1;
        if (row.size()>2048) return base::Diagnostic{path,at,"ini","line_too_long"};
        row=trim(row.substr(0,row.find(';')));
        if (row.empty() || row.front()=='#') continue;
        if (row.front()=='[') {
            if (row.back()!=']' || row.size()<3) return base::Diagnostic{path,at,"ini","invalid_section"};
            const auto name=trim(row.substr(1,row.size()-2));
            if (name.empty() || name.size()>128 || name.find_first_of("[]")!=name.npos || ini.size()>=256)
                return base::Diagnostic{path,at,"ini","invalid_section"};
            out=&ini[canonical(name)];
            continue;
        }
        const auto eq=row.find('=');
        auto key=trim(row.substr(0,eq));
        if (!out || eq==row.npos || key.empty() || key.size()>128 || ++count>4096)
            return base::Diagnostic{path,at,"ini","invalid_key"};
        // Like profile lookup, use the first occurrence of a key.
        out->emplace(canonical(key),IniValue{std::string(trim(row.substr(eq+1))),at});
    }
    if (ini.empty()) return base::Diagnostic{path,0,"ini","missing_section"};
    return ini;
}
} // namespace reht2::formats
