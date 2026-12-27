#include "launcher.hpp"
#include "launch_process.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace reht2::launcher {
namespace {
constexpr char appId[] = "4487840";

fs::path environment(const char* key) {
    const auto* value=SDL_getenv(key);
    return value ? fs::u8path(value) : fs::path{};
}

// Steam uses quoted KeyValues for both libraryfolders.vdf and appmanifest_*.acf.
// Skip comments, preserve escaped backslashes and only accept fields at the requested depth.
using Fields=std::multimap<std::string,std::string>;
Fields fields(const fs::path& path,int maxDepth) {
    std::error_code ec;
    if (fs::file_size(path,ec)>4*1024*1024 || ec) return {};
    std::ifstream in(path,std::ios::binary);
    Fields result;
    std::string key;
    int depth=0;
    for (char c; in.get(c);) {
        if (c=='/') { std::string ignore; std::getline(in,ignore); continue; }
        if (c=='{' || c=='}') {
            depth+=(c=='{' ? 1 : -1);
            if (depth<0 || depth>64) return {};
            key.clear();
            continue;
        }
        if (c!='"') continue;
        std::string token;
        while (in.get(c) && c!='"') {
            if (c=='\\' && (in.peek()=='\\' || in.peek()=='"')) in.get(c);
            if (c=='\0' || token.size()>=32768) return {};
            token+=c;
        }
        if (!in) return {};
        if (key.empty()) {
            key=token;
            for (char& ch:key) if (ch>='A' && ch<='Z') ch+=32;
        } else {
            if (depth>0 && depth<=maxDepth) result.emplace(key,token);
            key.clear();
        }
    }
    return depth==0 ? result : Fields{};
}

bool digits(const std::string& value) {
    return !value.empty() && value.find_first_not_of("0123456789")==value.npos;
}

fs::path importer() {
    auto root=game::sibling("reht2").parent_path();
    // Installed bin/ or a standard build/{Windows,Linux}/preset[/Release].
    for (int i=0;i<5 && root!=root.root_path();++i,root=root.parent_path()) {
        auto script=root/"tools"/"import_game.py";
        if (fs::is_regular_file(script) && (i==1 || fs::exists(root/"engine"/"CMakeLists.txt"))) return script;
    }
    throw std::runtime_error("Не найден tools/import_game.py из поставки reHT2");
}

void run_importer(const std::vector<std::string>& command,const fs::path& dest) {
    std::vector<const char*> args;
    for (const auto& word:command) args.push_back(word.c_str());
    args.push_back(nullptr);
    auto props=SDL_CreateProperties();
    SDL_SetPointerProperty(props,SDL_PROP_PROCESS_CREATE_ARGS_POINTER,args.data());
    SDL_SetNumberProperty(props,SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER,SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(props,SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN,true);
#ifdef _WIN32
    // Hide the console. SDL reports zero for detached processes, so also check the atomic output.
    SDL_SetBooleanProperty(props,SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN,true);
#endif
    std::unique_ptr<SDL_Process,decltype(&SDL_DestroyProcess)> proc(SDL_CreateProcessWithProperties(props),SDL_DestroyProcess);
    SDL_DestroyProperties(props);
    if (!proc) throw std::runtime_error("Для импорта установите Python 3.9+ · "+std::string(SDL_GetError()));
    int status=-1;
    size_t size=0;
    std::unique_ptr<void,decltype(&SDL_free)> bytes(SDL_ReadProcess(proc.get(),&size,&status),SDL_free);
    if (status!=0 || !fs::is_regular_file(dest/"set.json")) {
        std::string problem=bytes ? std::string(static_cast<char*>(bytes.get()),size) : "";
        while (!problem.empty() && (problem.back()=='\r'||problem.back()=='\n')) problem.pop_back();
        const auto last=problem.rfind('\n');
        if (last!=problem.npos) problem.erase(0,last+1);
        const auto marker=problem.find("error: ");
        if (marker!=problem.npos) problem.erase(0,marker+7);
        throw std::runtime_error(problem.empty()?"Ошибка импорта. Проверьте Python 3.9+ и путь к игре":problem);
    }
}
} // namespace

SteamInstallation steam_installation(const fs::path& path) {
    if (!path.is_absolute()) return {};
    auto root=path.lexically_normal();
    if (root.filename().empty()) root=root.parent_path();
    if (root==root.root_path()) return {};
    auto data=fields(root.parent_path().parent_path()/"appmanifest_4487840.acf",1);
    auto value=[&](const char* key) {
        const auto it=data.find(key);
        return it==data.end()?std::string{}:it->second;
    };
    const auto build=value("buildid");
    const auto dir=value("installdir");
    std::error_code ec;
    if (value("appid")!=appId || !digits(build) || build.size()>19 || build[0]=='0' ||
        dir.empty() || dir.find_first_of("/\\:")!=dir.npos || dir=="." || dir==".." ||
        !fs::equivalent(root,root.parent_path().parent_path()/"common"/fs::u8path(dir),ec) ||
        !fs::is_directory(root,ec)) return {};
    return {root,build,value("stateflags").empty() || value("stateflags")=="4"};
}

std::vector<SteamInstallation> locate_steam() {
    std::vector<fs::path> homes;
    const auto explicitHome=environment("REHT2_STEAM_ROOT");
    if (!explicitHome.empty()) homes.push_back(explicitHome);
    else {
        homes.push_back(environment("STEAM_COMPAT_CLIENT_INSTALL_PATH"));
#ifdef _WIN32
        wchar_t value[4096]{};
        DWORD size=sizeof(value);
        if (RegGetValueW(HKEY_CURRENT_USER,L"Software\\Valve\\Steam",L"SteamPath",RRF_RT_REG_SZ,
                         nullptr,value,&size)==ERROR_SUCCESS) homes.emplace_back(value);
        for (auto key:{"ProgramFiles(x86)","ProgramFiles"}) {
            auto dir=environment(key);
            if (!dir.empty()) homes.push_back(dir/"Steam");
        }
#else
        auto home=environment("HOME");
        if (!home.empty()) for (auto sub:{".local/share/Steam",".steam/steam",".steam/root",
                                         ".var/app/com.valvesoftware.Steam/.local/share/Steam"})
            homes.push_back(home/sub);
        auto xdg=environment("XDG_DATA_HOME");
        if (!xdg.empty()) homes.push_back(xdg/"Steam");
#endif
    }
    std::set<fs::path> libraries;
    for (const auto& home:homes) {
        if (!home.is_absolute()) continue;
        libraries.insert(home);
        for (const auto& [key,folder]:fields(home/"steamapps"/"libraryfolders.vdf",2)) {
            if (key!="path" && !digits(key)) continue;
            const auto path=fs::u8path(folder);
            if (path.is_absolute()) libraries.insert(path);
        }
    }
    std::vector<SteamInstallation> result;
    std::set<fs::path> seen;
    for (const auto& root:libraries) {
        auto apps=root/"steamapps";
        const auto data=fields(apps/"appmanifest_4487840.acf",1);
        const auto item=data.find("installdir");
        if (item==data.end() || item->second.find_first_of("/\\:")!=std::string::npos) continue;
        std::error_code ec;
        auto found=steam_installation(apps/"common"/fs::u8path(item->second));
        if (found.build.empty()) continue;
        auto absolute=fs::canonical(found.path,ec);
        if (!ec && seen.insert(absolute).second) result.push_back(found);
    }
    return result;
}

std::string install_source(const fs::path& store,const std::string& edition,const fs::path& path,
                           const std::string& expected) {
    if (edition!="steam" && edition!="gog" && edition!="cd") throw std::runtime_error("Неизвестный источник");
    if (path.empty() || !(fs::is_directory(path) || (edition=="cd" && fs::is_regular_file(path))))
        throw std::runtime_error("Укажите папку игры или образ CD");
    auto steam=edition=="steam"?steam_installation(path):SteamInstallation{};
    if (edition=="steam" && steam.build.empty())
        throw std::runtime_error("Не найден манифест Steam. Выберите папку установленной игры в steamapps/common");
    if (!expected.empty() && expected!=steam.build) throw std::runtime_error("Сборка изменилась. Обновите список");
    if (!steam.build.empty() && !steam.ready) throw std::runtime_error("Дождитесь окончания обновления Steam");
    const auto id=steam.build.empty()?edition:edition+"@"+steam.build;
    auto dest=store/fs::u8path(id);
    if (fs::exists(dest)) throw std::runtime_error("Этот набор уже установлен. Выберите его в списке");
#ifdef _WIN32
    const char* python="python.exe";
#else
    const char* python="python3";
#endif
    std::vector<std::string> command{python,"-X","utf8",importer().u8string(),edition,path.u8string(),
                                      "--engine",game::sibling("reht2").u8string(),"--out",dest.u8string(),"--playable"};
    if (!steam.build.empty()) command.insert(command.end(),{"--steam-build",steam.build});
    run_importer(command,dest);
    return id;
}
} // namespace reht2::launcher
