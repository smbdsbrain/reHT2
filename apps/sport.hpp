#pragma once
#include <reht2/assets/catalog.hpp>
#include <reht2/session/sport.hpp>
#include <filesystem>
#include <memory>

namespace sporting {
using namespace reht2;
using namespace model;
struct Options {
    std::filesystem::path data,capture;
    GameOptions rules{};
    Contestant player{"Player",21,0};
    unsigned count=2,ticks=0,port=0,timeout=10000,delay=0,quality=2;
    std::string bind="127.0.0.1",remote{};
    bool serve=false,headless=false,pilot=false,inspect=false,auto_start=false,view=false;
    SportInput input{};
};
template<class T> T checked(base::Result<T> result) {
    if (auto* error=std::get_if<base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}
struct Context {
    const Options& o;
    const ports::IReadStore& source;
    const assets::Catalog& data;
    const Arena& arena;
    std::uint64_t dataset;
};
struct Display {
    virtual ~Display()=default;
    bool quit=false,start=false,again=false;
    SportInput input{};
    unsigned keys=0;
    virtual void poll()=0;
    virtual void draw(const SportFrame&)=0;
};
std::unique_ptr<Display> screen(const Context&,const SportFrame&,unsigned id);
void render_check(const Context&,const SportFrame&,unsigned id);
} // namespace sporting
