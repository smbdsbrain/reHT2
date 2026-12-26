#include <reht2/assets/sound.hpp>
#include <reht2/formats/wave.hpp>

#include <algorithm>
#include <utility>

namespace reht2::assets {

namespace {
using Waves=std::vector<formats::Wave>;
base::Result<Waves> read(const ports::IReadStore& source,unsigned mb,const std::vector<std::string>& labels) {
    const std::string path = "common/common.res";
    auto file = source.open(path);
    if (!file) return base::Diagnostic{path,0,"sound","missing"};
    const auto n = std::min<std::uint64_t>(mb*1024*1024,file->size());
    ports::ByteBuffer prefix(static_cast<std::size_t>(n));
    auto transfer = file->read_at(0,prefix.data(),prefix.size());
    if (transfer.error != ports::IoError::none || transfer.count != n)
        return base::Diagnostic{path,0,"sound","read_failed"};
    return formats::select_waves(path,{prefix.data(),prefix.size()},labels);
}
}
base::Result<model::RoadBank> load_road_sounds(const ports::IReadStore& source) {
    constexpr const char* names[]={
        "idle","full","jidle","jfull","gear","start0","stop_eng","break","squeak","stones",
        "hit_suspension","hit","crash9","hitgrnd","explos","burning0","horn","carhorn","hornupgr",
        "extcar","police","helicopt","pager","photo","antiradar","sea",
        "driver1_m","police1_m","mafia1_m","oponent1_m","refuel","repair","shoot","hit_bullet"
    };
    static_assert(sizeof(names)/sizeof(*names)==model::index(model::Cue::count));
    std::vector<std::string> labels;
    for (auto name:names) labels.emplace_back(std::string("snd\\")+name+".wav");
    auto result=read(source,6,labels);
    if (auto* error=std::get_if<base::Diagnostic>(&result)) return *error;
    auto& waves=std::get<Waves>(result);
    model::RoadBank bank;
    for (unsigned i=0;i<bank.size();++i)
        bank[i]={waves[i].rate,std::move(waves[i].mono)};
    return bank;
}

base::Result<model::SoundBank> load_effects(const ports::IReadStore& source) {
    auto result=read(source,1,
        {"snd\\idle.wav","snd\\gear.wav","snd\\horn.wav","snd\\crash9.wav"});
    if (auto* error = std::get_if<base::Diagnostic>(&result)) return *error;
    auto& waves = std::get<std::vector<formats::Wave>>(result);
    model::SoundBank bank;
    for (unsigned i = 0; i < bank.size(); ++i)
        bank[i] = {waves[i].rate,std::move(waves[i].mono)};
    return bank;
}

base::Result<model::WeatherBank> load_weather_effects(const ports::IReadStore& source) {
    auto result=read(source,3,{"snd\\rain.wav","snd\\wind.wav","snd\\thunder.wav","snd\\wipers.wav"});
    if (auto* error=std::get_if<base::Diagnostic>(&result)) return *error;
    auto& waves=std::get<Waves>(result);
    model::WeatherBank bank;
    for (unsigned i=0;i<bank.clips.size();++i)
        bank.clips[i]={waves[i].rate,std::move(waves[i].mono)};
    return bank;
}
} // namespace reht2::assets
