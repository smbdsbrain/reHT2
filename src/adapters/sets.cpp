#include <reht2/adapters/sets.hpp>
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <algorithm>
#include <set>
#include <sstream>
#include <stdexcept>

namespace reht2::adapters {
namespace fs=std::filesystem;
namespace {
// A native course is decoded exclusively from its declared categories.
// Fail on even an optional legacy lookup after mounting, including in menus.
class ClosedStore final : public ports::IReadStore {
public:
    const ports::ResourceIndex& index() const noexcept override { return empty_; }
    std::unique_ptr<ports::IByteSource> open(std::string_view path) const override {
        throw base::Diagnostic{std::string(path),0,"native","undeclared_lookup"};
    }
private:
    ports::ResourceIndex empty_;
};
std::unique_ptr<ports::IReadStore> open(const Installation& entry) {
    auto store=open_directory(entry.root);
    if (const auto* d=std::get_if<base::Diagnostic>(&store)) throw *d;
    return std::get<std::unique_ptr<ports::IReadStore>>(std::move(store));
}
constexpr std::string_view header="reht2-selection\t1\n";
bool settings(base::ByteView bytes) {
    return bytes.size>header.size() &&
           std::string_view(reinterpret_cast<const char*>(bytes.data),header.size())==header;
}
}
Registry discover(const std::vector<fs::path>& roots) {
    Registry r;
    std::set<fs::path> scanned;
    std::set<std::string> ambiguous;
    for (const auto& root:roots) {
        const auto path=fs::canonical(root);
        if (!scanned.insert(path).second) continue;
        for (const auto& dir:fs::directory_iterator(path)) {
            if (!fs::is_directory(dir.symlink_status()) || fs::canonical(dir.path())!=dir.path()) continue;
            const auto file=dir.path()/"set.tsv";
            const auto json=dir.path()/"set.json";
            if (!fs::exists(fs::symlink_status(json)) && !fs::is_regular_file(fs::symlink_status(file))) continue;
            try {
                Installation entry;
                if (fs::exists(fs::symlink_status(json))) {
                    if (fs::exists(file)) throw std::runtime_error("two manifests");
                    entry=read_package(dir.path());
                } else {
                    const auto bytes=read_file(file,8192);
                    entry={dir.path(),assets::parse_manifest({reinterpret_cast<const char*>(bytes.data()),bytes.size()}),{}};
                }
                const auto id=entry.selection_id();
                if (ambiguous.count(id) || !r.installed.emplace(id,std::move(entry)).second) {
                    ambiguous.insert(id);
                    r.installed.erase(id);
                    r.problems.push_back(id+": duplicate id");
                }
            } catch (const base::Diagnostic& d) {
                r.problems.push_back(dir.path().filename().u8string()+": "+d.field+" "+d.reason);
            } catch (const std::exception& e) {
                r.problems.push_back(dir.path().filename().u8string()+": "+e.what());
            }
        }
    }
    std::sort(r.problems.begin(),r.problems.end());
    return r;
}
const Installation& Registry::find(const std::string& id) const {
    const auto it=installed.find(id);
    if (it==installed.end()) {
        const Installation* unique=nullptr;
        for (const auto& pair:installed) {
            if (pair.second.manifest.id!=id) continue;
            if (unique) throw std::invalid_argument("select an exact build: "+id+"@BUILDID");
            unique=&pair.second;
        }
        if (!unique) throw std::invalid_argument("unavailable resource set: "+id);
        return *unique;
    }
    return it->second;
}
Mounted mount(const Registry& r,const Selection& s) {
    const auto& entry=r.find(s.id);
    Mounted result{entry.root,open(entry),{}};
    std::vector<std::unique_ptr<ports::IReadStore>> stores;
    std::vector<assets::Layer> overlays;
    if (s.overlays.size()>16) throw std::invalid_argument("too many overlays");
    for (const auto& id:s.overlays) {
        const auto& overlay=r.find(id);
        stores.push_back(open(overlay));
        overlays.push_back({overlay.manifest,*stores.back()});
    }
    result.resources=assets::resolve({entry.manifest,*result.store},overlays);
    if (result.resources.independent()) result.store=std::make_unique<ClosedStore>();
    return result;
}

Selection read_selection(const fs::path& path) {
    const auto bytes=read_file(path,2048);
    if (!settings({bytes.data(),bytes.size()})) throw std::invalid_argument("invalid resource settings");
    std::istringstream input(std::string(bytes.begin()+static_cast<std::ptrdiff_t>(header.size()),bytes.end()));
    Selection s;
    std::getline(input,s.id);
    for (std::string id;std::getline(input,id);) s.overlays.push_back(id);
    return s;
}

void write_selection(const Registry& r,const Selection& s,const fs::path& path) {
    std::string data=std::string(header)+r.find(s.id).selection_id()+"\n";
    for (const auto& item:s.overlays) data+=r.find(item).manifest.id+"\n";
    publish(r.find(s.id).root,path,{reinterpret_cast<const std::uint8_t*>(data.data()),data.size()},settings,2048);
}
} // namespace reht2::adapters
