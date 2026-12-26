#include <reht2/formats/scene.hpp>
#include <string_view>

namespace reht2::formats {
namespace {
std::string fold(std::string_view s) {
    std::string out(s);
    for (auto& c:out) {
        if (c>='A' && c<='Z') c=static_cast<char>(c+'a'-'A');
        if (c=='\\') c='/';
    }
    return out;
}
std::string_view trim(std::string_view s) {
    const auto begin=s.find_first_not_of(" \t\r");
    return begin==s.npos ? std::string_view{} : s.substr(begin,s.find_last_not_of(" \t\r")-begin+1);
}
}
base::Result<Overlay> parse_overlay(const std::string& path,base::ByteView bytes,const Res& res) {
    if (!bytes.data || !bytes.size || bytes.size>1024*1024)
        return base::Diagnostic{path,0,"overlay","size"};
    std::set<std::string> files;
    for (const auto* group:{&res.textures,&res.masks,&res.palettes,&res.sounds,&res.backgrounds})
        for (const auto& file:*group)
            files.insert(fold(std::string_view(file.label).substr(0,file.label.find_first_of(" \t"))));
    // Resource labels are keys in this RES. They never reach the host file system.
    std::string_view text(reinterpret_cast<const char*>(bytes.data),bytes.size);
    Overlay out;
    std::vector<std::string>* current=nullptr;
    bool group=false;
    for (std::size_t i=0;i<text.size();) {
        auto end=text.find('\n',i);
        if (end==text.npos) end=text.size();
        const auto start=i;
        auto raw=text.substr(start,end-start);
        i=end+1;
        if (raw.size()>512 || raw.find('\0')!=raw.npos)
            return base::Diagnostic{path,start,"overlay","line"};
        auto row=trim(raw);
        if (row.empty()) continue;
        auto key=fold(row);
        if (key=="end") {
            if (!current || current->empty()) return base::Diagnostic{path,start,"end","unexpected"};
            current=nullptr;
        } else if (key=="overlay" || key.compare(0,8,"cluster ")==0) {
            if (current) return base::Diagnostic{path,start,"overlay","nested"};
            group=key=="overlay";
            if (group) {
                out.groups.emplace_back();
                current=&out.groups.back();
            } else {
                const auto name=fold(trim(row.substr(8)));
                auto p=out.clusters.emplace(name,std::vector<std::string>{});
                if (!p.second || name.empty()) return base::Diagnostic{path,start,"cluster","duplicate_or_empty"};
                current=&p.first->second;
            }
        } else {
            if (!current || (!group && !files.count(key)))
                return base::Diagnostic{path,start,"member","unknown"};
            current->push_back(std::move(key));
        }
    }
    if (current || out.clusters.empty()) return base::Diagnostic{path,text.size(),"overlay","incomplete"};
    for (const auto& list:out.groups) for (const auto& name:list)
        if (!out.clusters.count(name)) return base::Diagnostic{path,0,"cluster","unknown"};
    return out;
}
} // namespace reht2::formats
