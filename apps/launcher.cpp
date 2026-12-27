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

std::vector<TruckSection> truck_settings(const fs::path& path) {
    const auto doc=read_json(path);
    if (doc.at("schema")!="reht2.settings/1") throw std::runtime_error("Неизвестная схема truck.ini");
    std::vector<TruckSection> result;
    for (const auto& section:doc.at("sections")) {
        TruckSection group{section.at("id").get<std::string>(),{}};
        for (const auto& kv:section.at("entries")) {
            auto key=kv.at(0).get<std::string>(), value=kv.at(1).get<std::string>();
            if (key.size()>255 || value.size()>4096 || value.find('\0')!=value.npos)
                throw std::runtime_error("Недопустимый параметр truck.ini");
            group.entries.emplace_back(key,value);
        }
        result.push_back(std::move(group));
    }
    return result;
}

void save_truck(const Package& pack, const fs::path& installation) {
    if (!pack.truckEdited) return;
    auto sections=config::Json::array();
    for (const auto& group:pack.truck)
        sections.push_back({{"id",group.name},{"entries",group.entries}});
    const auto text=config::Json{{"schema","reht2.settings/1"},{"sections",sections}}.dump(2)+"\n";
    adapters::publish(installation,pack.profile/"truck.settings.json",
        {reinterpret_cast<const std::uint8_t*>(text.data()),text.size()},[](base::ByteView bytes) {
            const auto prior=config::Json::parse(bytes.data,bytes.data+bytes.size,nullptr,false);
            return prior.is_object() && prior.value("schema","")=="reht2.settings/1";
        },kMaxSettings);
}

void load(Package& pack,const adapters::Installation& source) {
    if (fs::is_directory(pack.profile)) {
        for (const auto& file:fs::directory_iterator(pack.profile))
            if (file.is_regular_file() && game::fold(file.path().extension().u8string())==".pl1") ++pack.saves;
    }
    const auto it=source.objects.find("truck.ini");
    if (it!=source.objects.end() && it->second.codec=="reht2.settings/1") {
        pack.defaults=truck_settings(source.root/it->second.path());
        const auto local=pack.profile/"truck.settings.json";
        pack.truck=fs::exists(local)?truck_settings(local):pack.defaults;
    }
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
        else if (arg=="--import") app.importEdition=next();
        else if (arg=="--source") app.source=fs::absolute(fs::u8path(next()));
        else if (arg=="--list-sources") app.listSources=true;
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
    const auto saved=app.profiles/"folders.json";
    if (fs::is_regular_file(saved)) {
        auto doc=read_json(saved);
        if (doc.value("schema","")=="reht2.folders/1")
            for (const auto& entry:doc.at("sets")) {
                auto path=fs::u8path(entry.get<std::string>());
                if (path.is_absolute()) app.extraRoots.push_back(std::move(path));
            }
    }
}
} // namespace

void Launcher::add_root(const fs::path& path) {
    auto root=fs::canonical(path);
    if (fs::is_regular_file(root/"set.json") || fs::is_regular_file(root/"set.tsv")) root=root.parent_path();
    if (game::games({root}).installed.empty()) throw std::runtime_error("В папке нет наборов reHT2");
    if (std::find(extraRoots.begin(),extraRoots.end(),root)!=extraRoots.end()) return;
    auto paths=config::Json::array();
    for (const auto& p:extraRoots) paths.push_back(p.u8string());
    paths.push_back(root.u8string());
    const auto text=config::Json{{"schema","reht2.folders/1"},{"sets",paths}}.dump(2)+"\n";
    fs::create_directories(profiles);
    adapters::publish(path,profiles/"folders.json",{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()},
        [](base::ByteView bytes) {
            const auto prior=config::Json::parse(bytes.data,bytes.data+bytes.size,nullptr,false);
            return prior.is_object() && prior.value("schema","")=="reht2.folders/1";
        },kMaxSettings);
    extraRoots.push_back(root);
}

void Launcher::discover(const std::string& preferred) {
    // A removable drive or an empty installation must not hide the rest of the catalog.
    std::vector<fs::path> available;
    std::string warning;
    auto search=roots;
    search.insert(search.end(),extraRoots.begin(),extraRoots.end());
    for (const auto& root : search) {
        std::error_code ec;
        if (fs::is_directory(root,ec)) available.push_back(root);
        else if (warning.empty()) warning = "Недоступен каталог " + root.u8string();
    }
    registry = game::games(available);
    if (fs::is_directory(store())) {
        auto local=game::games({store()});
        for (auto& pair:local.installed) registry.installed.insert_or_assign(pair.first,std::move(pair.second));
        registry.problems.insert(registry.problems.end(),local.problems.begin(),local.problems.end());
    }
    packs.clear();
    selected = -1;
    message.clear();
    for (const auto& [id, source] : registry.installed) {
        Package pack;
        pack.id = id;
        pack.edition=source.manifest.id;
        pack.title=title(pack.edition);
        pack.version = source.manifest.version;
        try {
            auto mount = adapters::mount(registry, {id, {}});
            game::inspect(mount, source);
            pack.profile = game::profile_for(mount, source, profiles);
            load(pack,source);
        } catch (const base::Diagnostic& d) {
            pack.problem = d.field + " " + d.reason;
        } catch (const std::exception& e) {
            pack.problem = describe(e.what());
        }
        packs.push_back(std::move(pack));
    }
    const auto rank=[&](const Package& p) {
        if (!p.problem.empty()) return 3;
        if (registry.find(p.id).steam_build) return 0;
        return p.edition=="steam"?2:1;
    };
    std::stable_sort(packs.begin(),packs.end(),[&](const Package& a,const Package& b){
        if (rank(a)!=rank(b)) return rank(a)<rank(b);
        return rank(a)==0 && (a.version.size()!=b.version.size()?a.version.size()>b.version.size():a.version>b.version);
    });
    for (int i=0; i<static_cast<int>(packs.size()); ++i)
        if (packs[i].id==preferred) selected=i;
    if (selected<0 && !preferred.empty()) {
        try {
            const auto& unique=registry.find(preferred);
            for (size_t i=0;i<packs.size();++i) if (packs[i].id==unique.selection_id()) selected=int(i);
        } catch (const std::invalid_argument&) {
            message="Выберите доступную сборку · "+preferred;
        }
    }
    if (selected<0 && !packs.empty()) selected=0;
    if (!registry.problems.empty() && message.empty()) message=registry.problems.front();
    if (message.empty() && !available.empty()) message=warning;
}

void Launcher::persist() {
    if (!ready()) throw std::runtime_error("Выберите доступный набор");
    auto& pack=packs[selected];
    const auto& source=registry.find(pack.id);
    game::inspect(adapters::mount(registry,{pack.id,{}}),source);
    save(pack,source.root);
    save_truck(pack,source.root);
    fs::create_directories(selection.parent_path());
    adapters::write_selection(registry,{pack.id,{}},selection);
    pack.truckEdited=false;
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
    if (applySettings) persist();
    else {
        fs::create_directories(selection.parent_path());
        adapters::write_selection(registry, {pack.id, {}}, selection);
    }
    return game::spawn_sibling("reht2", args);
}

int run(int argc, char** argv) {
    Launcher app;
    std::string requested;
    parse(app, argc, argv, requested);
    if (app.listSources) {
        for (const auto& entry:locate_steam())
            std::cout << "steam@" << entry.build << '\t' << entry.path.u8string() << '\n';
        return 0;
    }
    if (!app.importEdition.empty()) {
        std::string expected;
        if (app.source.empty() && app.importEdition=="steam") {
            auto found=locate_steam();
            if (found.size()!=1) throw std::runtime_error("Укажите папку Steam через --source");
            app.source=found.front().path;
            expected=found.front().build;
        }
        std::cout << install_source(app.store(),app.importEdition,app.source,expected) << '\n';
        return 0;
    }
    const bool restoring=requested.empty() && fs::is_regular_file(app.selection);
    if (restoring) {
        try {
            const auto previous=adapters::read_selection(app.selection);
            if (previous.overlays.empty()) requested=previous.id;
        } catch (const std::exception&) {
            app.force=true;
        }
    }
    app.discover(requested);
    if (app.selected>=0 && app.packs[app.selected].edition==requested && !app.registry.installed.count(requested)) {
        if (restoring) app.message="Прежний набор недоступен. Выберите сборку";
        else requested=app.packs[app.selected].id;
    }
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
                     "               [--choose-set | --resume | --check-set | --capture DIR]\n"
                     "               [--list-sources | --import steam|gog|cd [--source DIR_OR_ISO]]\n";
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
