#include <reht2/assets/resource_set.hpp>
#include <reht2/assets/fingerprint.hpp>

#include <algorithm>
#include <array>
#include <set>

namespace reht2::assets {
namespace {
constexpr std::array<std::string_view,13> categories{
    "geometry","materials","map","vehicles","economy","scenario","texture","climate","sounds","music","ui","font","locale"
};
constexpr std::size_t common=6;
[[noreturn]] void error(std::string field,std::string why) {
    throw base::Diagnostic{"set.tsv",0,std::move(field),std::move(why)};
}
bool name(std::string_view s) {
    return !s.empty() && s.size()<=64 && s.front()!='.' &&
        s.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.")==s.npos;
}
}

Manifest parse_manifest(std::string_view text) {
    if (text.empty() || text.size()>8192 || text.find('\0')!=text.npos) error("manifest","invalid_size_or_nul");
    std::map<std::string,std::string> fields;
    while (!text.empty()) {
        const auto n=text.find('\n');
        auto row=text.substr(0,n);
        text.remove_prefix(n==text.npos ? text.size() : n+1);
        if (!row.empty() && row.back()=='\r') row.remove_suffix(1);
        if (row.empty()) continue;
        const auto tab=row.find('\t');
        if (tab==row.npos || !tab || tab+1==row.size() || row.find('\t',tab+1)!=row.npos)
            error("row","expected_key_and_value");
        const std::string key(row.substr(0,tab));
        if (!fields.emplace(key,row.substr(tab+1)).second) error(key,"duplicate");
    }
    auto version=fields.extract("reht2-set");
    if (version.empty() || version.mapped()!="1") error("manifest","unsupported_version");
    if (fields.count("provider") && fields.at("provider")=="compiled") error("provider","requires_v3");
    return manifest_fields(std::move(fields));
}

Manifest manifest_fields(std::map<std::string,std::string> fields) {
    const auto take=[&](const char* key) {
        auto node=fields.extract(key);
        if (node.empty()) error(key,"missing");
        return std::move(node.mapped());
    };
    if (take("engine")!=std::to_string(resource_api)) error("engine","incompatible_api");
    Manifest m;
    m.id=take("id");
    m.version=take("version");
    if (!name(m.id) || !name(m.version)) error("id/version","invalid");
    const auto type=take("provider");
    if (type=="native") m.provider=Provider::native;
    else if (type=="compiled") m.provider=Provider::compiled;
    else if (type=="steam") m.provider=Provider::steam;
    else if (type=="gog") m.provider=Provider::gog;
    else if (type=="cd") m.provider=Provider::cd;
    else if (type=="overlay") {
        m.provider=Provider::overlay;
        m.base=take("base");
        if (fields.empty()) error(m.id,"empty_overlay");
    } else error("provider","unsupported");
    for (const auto& pair:fields) {
        const auto it=std::find(categories.begin(),categories.end(),pair.first);
        if (it==categories.end()) error(pair.first,"unknown_category");
        if (pair.second.find('\\')!=std::string::npos ||
            std::holds_alternative<base::Diagnostic>(ports::ResourceIndex::build({pair.second})))
            error(pair.first,"invalid_path");
    }
    m.files=std::move(fields);
    return m;
}

ResourceSet resolve(Layer root,const std::vector<Layer>& overlays) {
    ResourceSet result;
    result.manifest=root.manifest;
    if (root.manifest.provider==Provider::overlay) error(root.manifest.id,"base_required");
    Fingerprint key;
    key.field("reht2-set-1");
    key.word(resource_api);
    key.word(static_cast<unsigned>(root.manifest.provider));
    key.field(root.manifest.key());
    std::map<std::string,const Layer*> owner;
    for (const auto& pair:root.manifest.files) owner[pair.first]=&root;
    std::set<std::string> seen;
    for (const auto& layer:overlays) {
        const auto& m=layer.manifest;
        if (m.provider!=Provider::overlay || m.base!=root.manifest.key()) error(m.id,"incompatible_base");
        if (!seen.insert(m.id).second) error(m.id,"duplicate_overlay");
        result.overlays.push_back(m.key());
        key.field(m.key());
        for (const auto& pair:m.files) owner[pair.first]=&layer;
    }
    for (std::size_t i=0;i<categories.size();++i) {
        const std::string category(categories[i]);
        const auto found=owner.find(category);
        if (found==owner.end()) {
            if (result.independent() && i<common) error(category,"missing_category");
            continue;
        }
        if (!result.independent() && (i<common || category=="texture" || category=="climate")) error(category,"native_only");
        const auto& layer=*found->second;
        const auto& path=layer.manifest.files.at(category);
        auto& payload=result.contents[category];
        const auto record=layer.manifest.records.find(category);
        if (record!=layer.manifest.records.end()) {
            payload=record->second;
        } else {
            const auto file=layer.store.open(path);
            if (!file) throw base::Diagnostic{path,0,category,"missing_resource"};
            ports::ByteBuffer bytes;
            if (ports::read_all(*file,512*1024,bytes)!=ports::IoError::none || bytes.empty())
                throw base::Diagnostic{path,0,category,"invalid_size_or_read"};
            payload.assign(reinterpret_cast<const char*>(bytes.data()),bytes.size());
        }
        key.field(category);
        key.field(layer.manifest.key());
        key.field(path);
        key.word(payload.size());
        key.field(payload);
    }
    result.fingerprint=key.value();
    return result;
}
} // namespace reht2::assets
