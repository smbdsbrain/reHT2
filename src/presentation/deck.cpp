#include <reht2/presentation/deck.hpp>
#include <reht2/presentation/mixer.hpp>

#include <algorithm>
#include <charconv>

namespace reht2::presentation {
namespace {
constexpr std::string_view names[]={"master","engine","skid","player","force"};
std::uint32_t fold(std::uint32_t key,std::uint32_t v) noexcept {
    return (key^v)*16777619u;
}
static_assert(model::AudioState::output_rate==sample_rate);
std::uint64_t end(const model::Sample& s) noexcept {
    return std::uint64_t(s.pcm.size())*sample_rate;
}
}

bool Console::append(model::Sample clip) {
    if (count()==limit || editing_ || clip.pcm.size()>262144 ||
        (!clip.pcm.empty() && (clip.rate<8000 || clip.rate>96000))) return false;
    tracks_.push_back(std::move(clip));
    const auto& s=tracks_.back();
    live_.key=fold(fold(live_.key,s.rate),unsigned(s.pcm.size()));
    for (const auto v:s.pcm) live_.key=fold(live_.key,static_cast<std::uint16_t>(v));
    if (!s.pcm.empty()) {
        if (!available_) live_.index=count()-1;
        ++available_;
    }
    return true;
}
void Console::move(State& s,bool forward) const noexcept {
    if (!available_) return;
    do {
        s.index=(s.index+(forward ? 1 : count()-1))%count();
    } while (tracks_[s.index].pcm.empty());
    s.phase=0;
}
void Console::seek(State& s,bool forward) const noexcept {
    if (!available_) return;
    const auto& clip=tracks_[s.index];
    const auto step=std::uint64_t(clip.rate)*sample_rate;
    if (forward) {
        s.phase+=step;
        if (s.phase>=end(clip)) move(s,true);
    } else s.phase=s.phase>step ? s.phase-step : 0;
}
std::int16_t Console::sample() noexcept {
    if (!live_.playing || editing_) return 0;
    const auto& s=tracks_[live_.index];
    const auto value=s.pcm[static_cast<std::size_t>(live_.phase/sample_rate)];
    live_.phase+=s.rate;
    if (live_.phase>=end(s)) move(live_,true);
    return value;
}

bool Console::command(std::string_view word) noexcept {
    if (word=="open") {
        if (editing_) return false;
        draft_=live_; row_=0; editing_=true;
        return true;
    }
    auto& s=editing_ ? draft_ : live_;
    if (word=="apply" || word=="cancel") {
        if (!editing_) return false;
        if (word=="apply") live_=s;
        editing_=false;
    } else if (word=="up" || word=="down" || word=="left" || word=="right") {
        if (!editing_) return false;
        if (word=="up") row_=(row_+7)%8;
        else if (word=="down") row_=(row_+1)%8;
        else {
            const bool more=word=="right";
            if (row_<s.levels.size()) {
                auto& n=s.levels[row_];
                n=unsigned(std::clamp(int(n)+(more ? 5 : -5),0,100));
            } else if (row_==5) move(s,more);
            else if (row_==6) seek(s,more);
            else s.playing=more && available_;
        }
    } else if (word=="play" || word=="pause" || word=="toggle" || word=="stop") {
        s.playing=available_ && (word=="play" || (word=="toggle" && !s.playing));
        if (word=="stop") s.phase=0;
    } else if (word=="next" || word=="prev") move(s,word=="next");
    else if (word=="forward" || word=="rewind") seek(s,word=="forward");
    else {
        const auto sep=word.find('=');
        if (sep==word.npos || sep+1==word.size()) return false;
        const auto* key=std::find(std::begin(names),std::end(names),word.substr(0,sep));
        if (key==std::end(names)) return false;
        unsigned level=0;
        const auto* last=word.data()+word.size();
        const auto n=std::from_chars(word.data()+sep+1,last,level);
        if (n.ec!=std::errc{} || n.ptr!=last || level>100) return false;
        s.levels[static_cast<std::size_t>(key-names)]=level;
    }
    return true;
}

bool Console::pointer(double x,double y,int width,int height,bool click) noexcept {
    using M=model::MenuView;
    if (!editing_ || width<=0 || height<=0) return false;
    const auto scale=std::min(double(width)/M::width,double(height)/M::height);
    x=(x-width*.5)/scale+M::width*.5;
    y=(y-height*.5)/scale+M::height*.5-M::first;
    if (!(x>=M::left && x<M::right && y>=0 && y<8*M::row_height)) return false;
    const auto row=unsigned(y)/M::row_height;
    if (unsigned(y)%M::row_height>=M::row_height-4 || (row>=5 && !available_)) return false;
    const bool moved=row_!=row;
    row_=row;
    if (!click || x<M::right-122) return moved;
    return command(x<M::right-65 ? "left" : "right");
}

model::MenuView Console::screen() const {
    const auto& s=editing_ ? draft_ : live_;
    model::MenuView m;
    m.adjust=true;
    m.inside=true; m.cursor=row_;
    m.heading="ЗВУК И УПРАВЛЕНИЕ";
    m.nav={{"ГРОМКОСТЬ",""},{"РУЛЬ",""},{"ПЛЕЕР",""}};
    m.section=row_<4 ? 0u : row_==4 ? 1u : 2u;
    const char* labels[]={"ОБЩАЯ","ДВИГАТЕЛЬ","ТОРМОЖЕНИЕ","ПЛЕЕР","ОБРАТНАЯ СВЯЗЬ"};
    for (unsigned i=0;i<s.levels.size();++i)
        m.rows.push_back({labels[i],std::to_string(s.levels[i])+" / 100"});
    const auto sec=available_ ? s.phase/sample_rate/tracks_[s.index].rate : 0;
    m.rows.push_back({"ЗАПИСЬ",available_ ? std::to_string(s.index+1)+" / "+std::to_string(count()) : "НЕТ ЗАПИСЕЙ",available_!=0});
    m.rows.push_back({"ПОЗИЦИЯ",std::to_string(sec)+" С",available_!=0});
    m.rows.push_back({"ВОСПРОИЗВЕДЕНИЕ",s.playing ? "ВКЛ" : "ПАУЗА",available_!=0});
    m.hint="СТРЕЛКИ   НАСТРОЙКА        ENTER   ПРИНЯТЬ        ESC   ОТМЕНИТЬ";
    m.foot="ИГРА НА ПАУЗЕ";
    return m;
}

bool Console::restore(State s) noexcept {
    if (editing_ || !s.valid()) return false;
    if (s.key==live_.key) {
        if (available_ ? s.index>=count() || s.phase>=end(tracks_[s.index]) :
                          s.index || s.phase || s.playing) return false;
    } else {
        // Keep the user's sliders when the external playlist changes.
        s.index=0; s.phase=0; s.playing=false; s.key=live_.key;
        while (available_ && tracks_[s.index].pcm.empty()) ++s.index;
    }
    live_=s;
    return true;
}
} // namespace reht2::presentation
