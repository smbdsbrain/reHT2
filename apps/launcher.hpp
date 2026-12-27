#pragma once

#include "core/UserSettings.h"
#include "core/GameplayValues.h"
#include <reht2/adapters/sets.hpp>
#include <filesystem>
#include <string>
#include <vector>

namespace reht2::launcher {
namespace fs = std::filesystem;

struct SteamInstallation {
    fs::path path;
    std::string build;
    bool ready = false;
};
std::vector<SteamInstallation> locate_steam();
SteamInstallation steam_installation(const fs::path&);
std::string install_source(const fs::path&,const std::string&,const fs::path&,const std::string& expected={});

struct TruckSection {
    std::string name;
    std::vector<std::pair<std::string,std::string>> entries;
};

struct Package {
    std::string id, version, title, problem;
    fs::path profile;
    UserSettings settings;
    GameplayValues gameplay;
    std::string edition;
    std::vector<TruckSection> truck, defaults;
    bool truckEdited = false;
    int saves = 0;
};

struct Launcher {
    fs::path profiles, selection, capture, source;
    std::string importEdition;
    bool listSources = false;
    fs::path store() const { return profiles/"imports"; }
    std::vector<fs::path> roots, extraRoots;
    void add_root(const fs::path& path);
    adapters::Registry registry;
    std::vector<Package> packs;
    int selected = -1;
    std::string message;
    bool force = false, resume = false, check = false;
    bool ready() const { return selected >= 0 && packs[selected].problem.empty(); }
    void discover(const std::string& preferred);
    void persist();
    int play(bool applySettings);
};

int show(Launcher&);
} // namespace reht2::launcher
