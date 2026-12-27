#pragma once

#include "core/UserSettings.h"
#include "core/GameplayValues.h"
#include <reht2/adapters/sets.hpp>
#include <filesystem>
#include <string>
#include <vector>

namespace reht2::launcher {
namespace fs = std::filesystem;

struct Package {
    std::string id, version, title, problem;
    fs::path profile;
    UserSettings settings;
    GameplayValues gameplay;
    int roads = 0;
};

struct Launcher {
    fs::path profiles, selection, capture;
    std::vector<fs::path> roots;
    adapters::Registry registry;
    std::vector<Package> packs;
    int selected = -1;
    std::string message;
    bool force = false, resume = false, check = false;
    bool ready() const { return selected >= 0 && packs[selected].problem.empty(); }
    void discover(const std::string& preferred);
    int play(bool applySettings);
};

int show(Launcher&);
} // namespace reht2::launcher
