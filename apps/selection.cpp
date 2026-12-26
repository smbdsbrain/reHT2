#include "selection.hpp"
#include <algorithm>
#include <charconv>
#include <iostream>
#include <stdexcept>
#if defined(REHT2_SDL3)
#include <SDL3/SDL.h>
#elif defined(REHT2_GLES2)
#define SDL_MAIN_HANDLED
#include <SDL.h>
#endif

namespace trip {
namespace {
using OptionsList = std::vector<std::string>;

std::optional<std::size_t> ask(const std::string& title, const OptionsList& items, bool headless) {
#if defined(REHT2_GLES2) || defined(REHT2_SDL3)
    if (!headless) {
#ifndef REHT2_SDL3
        SDL_SetMainReady();
#endif
        constexpr std::size_t page = 4;
        std::size_t start = 0;
        for (;;) {
            std::vector<SDL_MessageBoxButtonData> buttons;
            const auto count = std::min(items.size()-start, page);
            for (std::size_t i = 0; i < count; ++i)
                buttons.push_back({0, static_cast<int>(i), items[start+i].c_str()});
            if (items.size() > page) buttons.push_back({0, -2, "Далее"});
            buttons.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, -1, "Отмена"});
            const SDL_MessageBoxData dialog{SDL_MESSAGEBOX_INFORMATION, nullptr, "reHT2",
                title.c_str(), static_cast<int>(buttons.size()), buttons.data(), nullptr};
            int selected = -1;
#ifdef REHT2_SDL3
            if (!SDL_ShowMessageBox(&dialog, &selected)) throw std::runtime_error(SDL_GetError());
#else
            if (SDL_ShowMessageBox(&dialog, &selected) != 0) throw std::runtime_error(SDL_GetError());
#endif
            if (selected == -2) {
                start = start+count == items.size() ? 0 : start+count;
                continue;
            }
            if (selected < 0) return {};
            return start+static_cast<std::size_t>(selected);
        }
    }
#else
    (void)headless;
#endif
    std::cerr << title << '\n';
    for (std::size_t i = 0; i < items.size(); ++i)
        std::cerr << i+1 << ". " << items[i] << '\n';
    std::cerr << "0. Отмена\n> ";
    std::string line;
    if (!std::getline(std::cin,line)) return {};
    std::size_t n = 0;
    const auto parsed = std::from_chars(line.data(),line.data()+line.size(),n);
    if (parsed.ec!=std::errc{} || parsed.ptr!=line.data()+line.size() || n>items.size())
        throw std::invalid_argument("invalid resource choice");
    if (n==0) return {};
    return n-1;
}
} // namespace

std::optional<reht2::adapters::Selection> choose_set(const reht2::adapters::Registry& registry, bool headless) {
    OptionsList bases;
    for (const auto& pair:registry.installed) {
        const auto& m=pair.second.manifest;
        if (m.provider!=reht2::assets::Provider::overlay) bases.push_back(m.key());
    }
    if (bases.empty()) throw std::invalid_argument("no installed base sets");
    const auto selected=ask("Настройки ресурсов · основной набор",bases,headless);
    if (!selected) return {};
    const auto& base=bases.at(*selected);
    reht2::adapters::Selection result{base.substr(0,base.find('@')),{}};
    OptionsList layers{"Готово"};
    for (const auto& pair:registry.installed) {
        const auto& m=pair.second.manifest;
        if (m.base==base) layers.push_back(m.key());
    }
    while (layers.size()>1 && result.overlays.size()<16) {
        const auto overlay=ask("Дополнения для "+base+" · поздние замены имеют приоритет",layers,headless);
        if (!overlay) return {};
        if (*overlay==0) break;
        const auto& key=layers.at(*overlay);
        result.overlays.push_back(key.substr(0,key.find('@')));
        layers.erase(layers.begin()+static_cast<std::ptrdiff_t>(*overlay));
    }
    return result;
}
} // namespace trip
