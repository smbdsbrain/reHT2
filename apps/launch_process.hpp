#pragma once

#include <SDL3/SDL.h>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

namespace reht2::game {
inline std::filesystem::path sibling(const std::string& name) {
    const char* dir = SDL_GetBasePath();
    if (!dir) throw std::runtime_error(SDL_GetError());
    auto path = std::filesystem::u8path(dir) / name;
#ifdef _WIN32
    path += ".exe";
#endif
    return path;
}

// No shell, no interpolation. SDL passes UTF-8 paths, including spaces, on both platforms.
inline int spawn_sibling(const std::string& name, const std::vector<std::string>& args, bool wait = false) {
    const auto program = sibling(name).u8string();
    std::vector<const char*> argv{program.c_str()};
    for (const auto& arg : args) argv.push_back(arg.c_str());
    argv.push_back(nullptr);
    const auto props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, !wait);
    SDL_Process* child = SDL_CreateProcessWithProperties(props);
    SDL_DestroyProperties(props);
    if (!child) throw std::runtime_error(name + " · " + SDL_GetError());
    int status = 0;
    const bool ok = !wait || SDL_WaitProcess(child, true, &status);
    SDL_DestroyProcess(child);
    if (!ok) throw std::runtime_error(SDL_GetError());
    return status;
}
} // namespace reht2::game
