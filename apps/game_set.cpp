#include "game_set.hpp"

#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/fingerprint.hpp>
#include "third_party/nlohmann/json.hpp"

#include <fstream>
#include <stdexcept>

namespace reht2::game {
namespace fs = std::filesystem;

adapters::Registry games(const std::vector<fs::path>& roots) {
    auto registry = adapters::discover(roots);
    // Historical short-route manifests are fixtures for the archived CLI only.
    for (auto it = registry.installed.begin(); it != registry.installed.end();) {
        const auto provider = it->second.manifest.provider;
        if (provider == assets::Provider::native || provider == assets::Provider::overlay)
            it = registry.installed.erase(it);
        else ++it;
    }
    return registry;
}

std::string fold(std::string key) {
    for (char& ch : key) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    }
    return key;
}

fs::path profile_for(const adapters::Mounted& pack, const adapters::Installation& source, const fs::path& parent) {
    assets::Fingerprint id;
    id.word(pack.resources.fingerprint);
    if (source.objects.empty()) {
        // Preserve the v1 TECH/WAY identity for existing profiles.
        auto data = assets::load_catalog(*pack.store);
        if (auto* problem = std::get_if<base::Diagnostic>(&data)) throw *problem;
        id.word(std::get<assets::Catalog>(data).dataset_id);
    } else {
        for (const auto& entry : source.objects) {
            id.field(entry.first);
            id.field(entry.second.digest);
        }
    }
    const auto path = fs::weakly_canonical(fs::absolute(parent)) /
        (pack.resources.manifest.key() + "-" + std::to_string(id.value()));
    for (auto p = path; ; p = p.parent_path()) {
        if (fs::exists(p / "set.tsv") || fs::exists(p / "set.json") || fs::exists(p / "vehicle.tech"))
            throw std::invalid_argument("profile inside an installation");
        if (p == p.root_path()) break;
    }
    if (fs::is_symlink(path)) throw std::invalid_argument("profile is a link");
    if (fs::exists(path) && fs::canonical(path) != path)
        throw std::invalid_argument("profile redirects to another directory");
    return path;
}

void prepare_profile(const fs::path& path) {
    fs::create_directories(path);
    if (fs::canonical(path) != path) throw std::invalid_argument("profile redirects to another directory");
}

std::map<std::string,std::string> inspect(const adapters::Mounted& pack, const adapters::Installation& source) {
    const auto& disk = pack.store->index().names();
    std::map<std::string,std::string> names;
    if (!source.objects.empty()) {
        for (const auto& [alias, object] : source.objects) {
            const auto path = object.path();
            if (object.text.empty() && (!disk.count(path) || fs::file_size(pack.root / path) != object.size))
                throw std::invalid_argument("missing or truncated object: " + alias);
            if (fs::path(path).extension()==".rpk") {
                std::ifstream input(pack.root / path, std::ios::binary);
                char magic[4];
                if (!input.read(magic,4) || std::string(magic,4)!="RHP3")
                    throw std::invalid_argument("invalid compiled asset: "+alias);
            }
            names.emplace(alias, path);
        }
    } else if (const auto report = disk.find("reht2-local.json"); report != disk.end()) {
        const auto bytes = adapters::read_file(pack.root / fs::u8path(report->second), 4 * 1024 * 1024);
        const auto info = nlohmann::json::parse(bytes, nullptr, false);
        if (!info.contains("files") || !info["files"].is_object())
            throw std::invalid_argument("invalid import inventory");
        for (const auto& entry : info["files"].items()) {
            const auto key = fold(entry.key());
            if (!disk.count(key)) throw std::invalid_argument("missing imported file: " + key);
            names.emplace(key, disk.at(key));
        }
    } else names = disk;
    for (const char* file : {"vehicle.tech", "truck.ini", "kmjin.ini", "menu.fon", "mess.txt", "common/common.res",
                            "common/trucks.b3d", "merchandise.sch", "load.res", "env/bf.way"}) {
        if (!names.count(file))
            throw std::invalid_argument(std::string("missing ") + file + " (repeat tools/import_game.py in a new directory)");
    }
    return names;
}
} // namespace reht2::game
