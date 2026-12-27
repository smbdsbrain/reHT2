#include "game.hpp"
#include "core/Headless.h"
#include <charconv>
#include <iomanip>
#include "selection.hpp"
#include "trip_program.hpp"

#include <reht2/adapters/sets.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/fingerprint.hpp>
#include "io/FilePath.h"
#include "platform/Platform.h"
#include "third_party/nlohmann/json.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <stdexcept>

namespace reht2::game {
namespace fs = std::filesystem;
namespace {
struct GameFiles {
    fs::path profile;
    std::map<std::string, fs::path> resources;
};
// Populated before the first game resource is opened. No I/O during static initialisation.
const GameFiles* active = nullptr;

std::string fold(std::string key) {
    for (char& ch : key) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    }
    return key;
}

fs::path preferences() {
#ifndef REHT2_NO_EXTERNAL_SCRIPTS
    if (const auto* out = std::getenv("KING_HARNESS_OUT")) return fs::absolute(fs::u8path(out));
#endif
    std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("reHT2", "profiles"), SDL_free);
    if (!path) throw std::runtime_error(SDL_GetError());
    return fs::u8path(path.get());
}

fs::path profile_for(const adapters::Mounted& pack, const fs::path& parent) {
    // TECH and WAY are part of the save identity, including on an updated installation.
    auto data = assets::load_catalog(*pack.store);
    if (auto* problem = std::get_if<base::Diagnostic>(&data)) throw *problem;
    assets::Fingerprint id;
    id.word(pack.resources.fingerprint);
    id.word(std::get<assets::Catalog>(data).dataset_id);
    const auto path = fs::weakly_canonical(fs::absolute(parent)) /
        (pack.resources.manifest.key() + "-" + std::to_string(id.value()));
    for (auto p = path; ; p = p.parent_path()) {
        if (fs::exists(p / "set.tsv") || fs::exists(p / "vehicle.tech"))
            throw std::invalid_argument("profile inside an installation");
        if (p == p.root_path()) break;
    }
    if (fs::is_symlink(path)) throw std::invalid_argument("profile is a link");
    fs::create_directories(path);
    if (fs::canonical(path) != path) throw std::invalid_argument("profile redirects to another directory");
    return path;
}

GameFiles project(const adapters::Mounted& pack, const fs::path& parent) {
    const auto& names = pack.store->index().names();
    // A previous run of a different executable may have left player files in the import.
    // Never serve those through the read-only mount while writing to another profile.
    std::set<std::string> inventory;
    const auto report = names.find("reht2-local.json");
    if (report != names.end()) {
        const auto bytes = adapters::read_file(pack.root / fs::u8path(report->second), 4 * 1024 * 1024);
        const auto info = nlohmann::json::parse(bytes, nullptr, false);
        if (!info.contains("files") || !info["files"].is_object())
            throw std::invalid_argument("invalid import inventory");
        for (const auto& entry : info["files"].items()) {
            const auto key = fold(entry.key());
            if (!names.count(key)) throw std::invalid_argument("missing imported file: " + key);
            inventory.emplace(key);
        }
    }
    for (const char* file : {"truck.ini", "kmjin.ini", "menu.fon", "mess.txt", "common/common.res",
                            "common/trucks.b3d", "merchandise.sch", "load.res", "env/bf.way"}) {
        if (!names.count(file) || (report != names.end() && !inventory.count(file)))
            throw std::invalid_argument(std::string("missing ") + file + " (repeat tools/import_game.py in a new directory)");
    }
    GameFiles files;
    files.profile = profile_for(pack, parent);
    for (const auto& pair : names) {
        const auto& key = pair.first;
        if (report != names.end() && !inventory.count(key)) continue;
        if (key.size() >= 4 && key.compare(key.size()-4,4,".pl1") == 0) continue;
        const auto relative = fs::u8path(pair.second);
        if (key == "truck.ini" || key == "kmjin.ini") {
            // Original controls and video options are editable per profile.
            const auto target = files.profile / key;
            if (fs::is_symlink(target)) throw std::invalid_argument("profile file is a link");
            fs::copy_file(pack.root / relative, target, fs::copy_options::skip_existing);
            continue;
        }
        if (key == "set.tsv" || key == "reht2-local.json") continue;
        files.resources.emplace(key, pack.root / relative);
        for (auto dir = relative.parent_path(); !dir.empty(); dir = dir.parent_path())
            files.resources.emplace(fold(dir.generic_u8string()), pack.root / dir);
    }
    return files;
}

int launch(std::vector<std::string> args) {
    if (std::find(args.begin(), args.end(), "--help") != args.end()) {
        std::cout << "reht2 --sets DIR [--sets DIR ...] --list-sets\n"
                     "reht2 --sets DIR (--set ID | --choose-set) [--profile DIR] [--set-settings FILE]\n"
                     "reht2 --sets DIR --set-settings FILE [--check-set]\n"
                     "reht2 --set harbor [--headless] [--overlay parcel] [--pilot]\n";
        return 0;
    }
    const auto has = [&](const char* key) { return std::find(args.begin(), args.end(), key) != args.end(); };
    const bool headless = has("--headless");
    unsigned ticks = 80;

    std::vector<fs::path> roots;
    fs::path settings, profile;
    adapters::Selection choice;
    std::vector<std::string> pass;
    bool check = false, choose = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const auto& arg = args[i];
        auto next = [&]() -> const std::string& {
            if (++i == args.size()) throw std::invalid_argument("missing value for " + arg);
            return args[i];
        };
        if (arg == "--sets") roots.push_back(fs::u8path(next()));
        else if (arg == "--profile") profile = fs::u8path(next());
        else if (arg == "--set-settings") settings = fs::u8path(next());
        else if (arg == "--set") choice.id = next();
        else if (arg == "--overlay") choice.overlays.push_back(next());
        else if (arg == "--headless") continue;
        else if (arg == "--check-set") check = true;
        else if (arg == "--choose-set") choose = true;
        else pass.push_back(arg);
    }
    // Preserve the supplied test harness convention (working directory is the imported set).
    if (roots.empty() && choice.id.empty() && !choose && settings.empty() && fs::is_regular_file("set.tsv")) {
        const auto bytes = adapters::read_file("set.tsv", 8192);
        choice.id = assets::parse_manifest({reinterpret_cast<const char*>(bytes.data()), bytes.size()}).id;
        roots.push_back(fs::current_path().parent_path());
    }
    if (roots.empty()) roots.emplace_back("sets");
    auto registry = adapters::discover(roots);
    for (const auto& issue : registry.problems) std::cerr << "Resource set: " << issue << '\n';
    if (has("--list-sets")) {
        for (const auto& pair : registry.installed) {
            const auto& m = pair.second.manifest;
            std::cout << m.id << '\t' << m.version << '\t' << (m.base.empty() ? "base" : m.base) << '\n';
        }
        return registry.problems.empty() ? 0 : 1;
    }
    if (choose && (!choice.id.empty() || !choice.overlays.empty()))
        throw std::invalid_argument("choose --choose-set or an explicit selection");
    if (choice.id.empty() && !choice.overlays.empty()) throw std::invalid_argument("missing base set");
    const bool restore = choice.id.empty() && !choose && !settings.empty();
    if (restore) choice = adapters::read_selection(settings);
    if (choice.id.empty()) {
        const auto selected = trip::choose_set(registry, check || headless);
        if (!selected) return 0;
        choice = *selected;
    }
    const auto& selected = registry.find(choice.id);
    if (selected.manifest.provider == assets::Provider::native) {
        std::vector<std::string> native{args.front(), "--set", choice.id};
        for (const auto& root : roots) native.insert(native.end(), {"--sets", root.u8string()});
        for (const auto& layer : choice.overlays) native.insert(native.end(), {"--overlay", layer});
        if (!restore && !settings.empty()) native.insert(native.end(), {"--set-settings", settings.u8string()});
        if (check) native.insert(native.end(), {"--headless", "--ticks", "1"});
        else if (headless) native.emplace_back("--headless");
        native.insert(native.end(), pass.begin(), pass.end());
        auto result = trip::execute(native, false);
        while (result == 30) result = trip::execute(native, true);
        return result;
    }
    const auto pack = adapters::mount(registry, choice);
    if (!pack.resources.contents.empty())
        throw std::invalid_argument("full game does not yet support replacing original categories");
    if (profile.empty()) profile = preferences();
    if (headless) profile /= "headless";
    if (headless && !check) {
        if (!pass.empty()) {
            if (pass.size() != 2 || pass.front() != "--ticks") throw std::invalid_argument("expected --ticks N");
            const auto& n = pass.back();
            auto rc = std::from_chars(n.data(), n.data()+n.size(), ticks);
            if (rc.ec != std::errc{} || rc.ptr != n.data()+n.size() || ticks < 1 || ticks > 1000000)
                throw std::invalid_argument("bad tick count");
            pass.clear();
        }
        gHeadless.ticks = ticks;
        SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER, "dummy", SDL_HINT_OVERRIDE);
    }
    const auto files = project(pack, profile);
    if (!restore && !settings.empty()) adapters::write_selection(registry, choice, settings);
    std::string command;
    for (const auto& arg : pass) {
        if (!command.empty()) command += ' ';
        command += arg;
    }
    fs::current_path(files.profile);
    active = &files;
    FilePath::InvalidateCache();
    if (check) {
        std::cout << "{\"set\":\"" << selected.manifest.key() << "\",\"assets\":" << files.resources.size()
                  << ",\"maps\":" << FilePath::ListFiles("env", "*.way").size() << "}\n";
        active = nullptr;
        return 0;
    }
    const int code = GameMain(command.c_str());
    if (gHeadless.active()) {
        if (!gHeadless.finished || code != 0) throw std::runtime_error("Enhanced did not complete the requested world frames");
        std::cout << "{\"engine\":\"enhanced\",\"set\":\"" << selected.manifest.key()
                  << "\",\"ticks\":" << gHeadless.completed << ",\"players\":" << gHeadless.players
                  << ",\"state\":\"" << std::hex << std::setw(16) << std::setfill('0') << gHeadless.state
                  << "\",\"graphics\":\"none\"}\n";
    }
    active = nullptr;
    return code;
}
} // namespace

std::string installed(const char* path) {
    if (!active || !path || !*path) return {};
    auto relative = fs::u8path(FilePath::GameToUtf8(FilePath::NormalizePath(path)));
    if (relative.is_absolute()) relative = relative.lexically_relative(active->profile);
    auto key = fold(relative.lexically_normal().generic_u8string());
    if (!key.empty() && key.back() == '/') key.pop_back();
    const auto it = active->resources.find(key);
    if (it == active->resources.end()) return {};
#ifdef _WIN32
    return FilePath::Utf8ToGame(it->second.u8string());
#else
    return it->second.string();
#endif
}

int start(int argc, char** argv) try {
    return launch(std::vector<std::string>(argv, argv + argc));
} catch (const base::Diagnostic& d) {
    std::cerr << d.path << ':' << d.offset << ' ' << d.field << ' ' << d.reason << '\n';
    return 1;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 2;
}
} // namespace reht2::game
