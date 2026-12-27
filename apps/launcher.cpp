#include "launcher.hpp"
#include "game_set.hpp"
#include "launch_process.hpp"

#include "core/Version.h"
#include "core/config/JsonValue.h"
#include "platform/sdl/SdlVideo.h"
#include <reht2/adapters/output.hpp>
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <memory>
#include <stdexcept>

// Diagnostics for the shared Enhanced setting traits. There is no game log in this process.
void DebugLog(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

bool platform::EnsureSdlVideo() {
    return SDL_WasInit(SDL_INIT_VIDEO) || SDL_InitSubSystem(SDL_INIT_VIDEO);
}

namespace reht2::launcher {
namespace {
constexpr size_t kMaxSettings = 4*1024*1024;

config::Json read_json(const fs::path& path) {
    if (fs::is_symlink(path)) throw std::runtime_error("Ссылка вместо файла настроек");
    const auto bytes = adapters::read_file(path, kMaxSettings);
    auto json = config::Json::parse(bytes.begin(), bytes.end(), nullptr, false, true);
    if (!json.is_object()) throw std::runtime_error("Ошибка JSON в " + path.filename().u8string());
    return json;
}

fs::path config_path(const Package& pack) {
    const auto folder = pack.profile / "config";
    if (fs::is_symlink(folder) || (fs::exists(folder) && fs::canonical(folder) != folder))
        throw std::runtime_error("Папка настроек ведёт за пределы профиля");
    return folder / "settings.json";
}

void load(Package& pack) {
    const auto path = config_path(pack);
    auto root = fs::exists(path) ? config::FromJson(read_json(path)) : config::Value::MakeObject();
    gUserSettings.Load(root, config::Context{path.u8string()});
    pack.settings = gUserSettings;
    pack.gameplay = GameplayValues::Current();
}

void save(const Package& pack, const fs::path& installation) {
    game::prepare_profile(pack.profile);
    const auto path = config_path(pack);
    fs::create_directories(path.parent_path());
    // Read again so unrelated sections and unknown keys survive.
    auto root = fs::exists(path) ? config::FromJson(read_json(path)) : config::Value::MakeObject();
    gUserSettings = pack.settings;
    pack.gameplay.Apply();
    gUserSettings.Save(root);
    root.Slot("version") = config::Value(kGameVersion);
    const std::string text = config::ToJson(root).dump(4) + "\n";
    adapters::publish(installation, path, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()},
        [](base::ByteView bytes) {
            return config::Json::parse(bytes.data, bytes.data+bytes.size, nullptr, false, true).is_object();
        }, kMaxSettings);
}

std::string title(const std::string& id) {
    if (id=="steam") return "Steam";
    if (id=="gog") return "GOG";
    if (id=="cd") return "CD";
    if (id=="harbor") return "Harbor";
    return id;
}

std::string describe(const std::string& error) {
    if (error.rfind("missing ", 0)==0)
        return "Не хватает " + error.substr(8, error.find(" (")-8);
    if (error.rfind("invalid compiled asset", 0)==0) return "Повреждён объект RPK";
    return error;
}

void parse(Launcher& app, int argc, char** argv, std::string& requested) {
    const auto dir = game::sibling("reht2").parent_path();
    const auto configFile = dir / "reht2_launcher.json";
    for (int i=1; i<argc; ++i) {
        const std::string arg = argv[i];
        auto next = [&]() -> std::string {
            if (++i==argc) throw std::invalid_argument("Нет значения для " + arg);
            return argv[i];
        };
        if (arg=="--sets") app.roots.push_back(fs::absolute(fs::u8path(next())));
        else if (arg=="--set") requested=next();
        else if (arg=="--profile") app.profiles=fs::absolute(fs::u8path(next()));
        else if (arg=="--set-settings") app.selection=fs::absolute(fs::u8path(next()));
        else if (arg=="--choose-set" || arg=="-display" || arg=="/display") app.force=true;
        else if (arg=="--resume") app.resume=true;
        else if (arg=="--check-set") app.check=true;
        else if (arg=="--capture") app.capture=fs::absolute(fs::u8path(next()));
        else throw std::invalid_argument("Неизвестный параметр " + arg);
    }
    if (fs::is_regular_file(configFile)) {
        const auto data=read_json(configFile);
        auto resolve = [&](const config::Json& path) { return (dir/fs::u8path(path.get<std::string>())).lexically_normal(); };
        if (app.roots.empty() && data.contains("sets"))
            for (const auto& root : data.at("sets")) app.roots.push_back(resolve(root));
        if (app.profiles.empty() && data.contains("profile")) app.profiles=resolve(data.at("profile"));
        if (app.selection.empty() && data.contains("selection")) app.selection=resolve(data.at("selection"));
    }
    if (app.roots.empty()) {
        for (auto path : {dir/"sets", dir.parent_path()/"sets", fs::current_path()/"sets"}) {
            if (fs::is_directory(path)) app.roots.push_back(fs::canonical(path));
        }
        if (app.roots.empty()) app.roots.push_back(dir.parent_path()/"sets");
    }
    std::sort(app.roots.begin(), app.roots.end());
    app.roots.erase(std::unique(app.roots.begin(), app.roots.end()), app.roots.end());
    if (app.profiles.empty()) {
        std::unique_ptr<char, decltype(&SDL_free)> path(SDL_GetPrefPath("reHT2","profiles"), SDL_free);
        if (!path) throw std::runtime_error(SDL_GetError());
        app.profiles=fs::u8path(path.get());
    }
    if (app.selection.empty()) app.selection=app.profiles/"active.cfg";
}
} // namespace

void Launcher::discover(const std::string& preferred) {
    // A removable drive or an empty installation must not hide the rest of the catalog.
    std::vector<fs::path> available;
    std::string warning;
    for (const auto& root : roots) {
        std::error_code ec;
        if (fs::is_directory(root,ec)) available.push_back(root);
        else if (warning.empty()) warning = "Недоступен каталог " + root.u8string();
    }
    registry = game::games(available);
    packs.clear();
    selected = -1;
    message.clear();
    for (const auto& [id, source] : registry.installed) {
        Package pack;
        pack.id = id;
        pack.title = title(id);
        pack.version = source.manifest.version;
        try {
            auto mount = adapters::mount(registry, {id, {}});
            const auto objects = game::inspect(mount, source);
            for (const auto& [key, file] : objects)
                if (key.rfind("env/",0)==0 && key.size()>4 && key.compare(key.size()-4,4,".way")==0) ++pack.roads;
            pack.profile = game::profile_for(mount, source, profiles);
            load(pack);
        } catch (const base::Diagnostic& d) {
            pack.problem = d.field + " " + d.reason;
        } catch (const std::exception& e) {
            pack.problem = describe(e.what());
        }
        packs.push_back(std::move(pack));
    }
    std::stable_partition(packs.begin(), packs.end(), [](const auto& p) { return p.problem.empty(); });
    for (int i=0; i<static_cast<int>(packs.size()); ++i)
        if (packs[i].id==preferred) selected=i;
    if (selected<0 && !preferred.empty()) message="Набор «"+preferred+"» не найден";
    if (selected<0 && !packs.empty()) selected=0;
    if (!registry.problems.empty() && message.empty()) message=registry.problems.front();
    if (message.empty() && !available.empty()) message=warning;
}

int Launcher::play(bool applySettings) {
    if (!ready()) throw std::runtime_error("Выберите доступный набор");
    const auto& pack=packs[selected];
    const auto& source=registry.find(pack.id);
    // Pass exactly one root and ID. A sibling with the same ID in a different root cannot take over.
    std::vector<std::string> args{"--sets",source.root.parent_path().u8string(),"--set",pack.id,
                                  "--profile",profiles.u8string()};
    if (check) {
        args.push_back("--check-set");
        return game::spawn_sibling("reht2", args, true);
    }
    if (!fs::is_regular_file(game::sibling("reht2"))) throw std::runtime_error("Рядом с лаунчером нет reHT2");
    auto mount = adapters::mount(registry, {pack.id, {}});
    game::inspect(mount, source);
    if (applySettings) save(pack, source.root);
    fs::create_directories(selection.parent_path());
    adapters::write_selection(registry, {pack.id, {}}, selection);
    return game::spawn_sibling("reht2", args);
}

int run(int argc, char** argv) {
    Launcher app;
    std::string requested;
    parse(app, argc, argv, requested);
    if (requested.empty() && fs::is_regular_file(app.selection)) {
        try {
            const auto previous=adapters::read_selection(app.selection);
            if (previous.overlays.empty()) requested=previous.id;
        } catch (const std::exception&) {
            app.force=true;
        }
    }
    app.discover(requested);
    if (app.check) {
        if (requested.empty()) throw std::runtime_error("Укажите --set или сохранённый выбор");
        if (app.selected<0 || app.packs[app.selected].id!=requested)
            throw std::runtime_error("Не найден набор " + requested);
        if (!app.ready()) throw std::runtime_error(requested+" · "+app.packs[app.selected].problem);
        return app.play(false);
    }
    if (app.capture.empty() && !app.force && app.ready() && app.packs[app.selected].id==requested &&
        (app.resume || !app.packs[app.selected].settings.graphics.display.showDialog) && !platform::IsShiftHeld())
        return app.play(false);
    return show(app);
}
} // namespace reht2::launcher

int main(int argc, char** argv) try {
    if (argc==2 && std::string(argv[1])=="--help") {
        std::cout << "reht2_launcher [--sets DIR ...] [--profile DIR] [--set-settings FILE] [--set ID]\n"
                     "               [--choose-set | --resume | --check-set | --capture DIR]\n";
        return 0;
    }
    const int result = reht2::launcher::run(argc, argv);
    SDL_Quit();
    return result;
} catch (const std::exception& e) {
    std::cerr << "reHT2: " << e.what() << '\n';
    SDL_Quit();
    return 2;
}
