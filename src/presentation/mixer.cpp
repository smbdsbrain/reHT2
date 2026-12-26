#include <reht2/presentation/mixer.hpp>

#include <algorithm>
#include <cstring>
#include <cmath>

namespace reht2::presentation {

PcmBlock Mixer::mix(const model::SoundBank& bank, const model::TripState& s) noexcept {
    using namespace model;
    PcmBlock result{};
    if (s.drive.tick <= last_tick_) return result;
    last_tick_ = s.drive.tick;
    voices_[idle].playing = !s.drive.ignition_off;
    if (s.events & shifted) voices_[gear] = {0,true};
    if (s.events & honked) voices_[horn] = {0,true};
    if (s.events & impact) voices_[crash] = {0,true};
    const auto pitch = static_cast<unsigned>(std::clamp(s.drive.rpm/1200.,.75,2.4)*1024);
    constexpr std::uint64_t unit = sample_rate * 1024;
    for (auto& sample : result) {
        int sum = 0;
        for (unsigned i = 0; i < voices_.size(); ++i) {
            auto& v = voices_[i];
            const auto& clip = bank[i];
            if (!v.playing || clip.pcm.empty()) continue;
            const auto count = clip.pcm.size()*unit;
            if (v.phase >= count) {
                if (i != idle) { v.playing = false; continue; }
                v.phase %= count;
            }
            sum += clip.pcm[static_cast<std::size_t>(v.phase/unit)] / (i == idle ? 3 : 2);
            v.phase += static_cast<std::uint64_t>(clip.rate)*(i == idle ? pitch : 1024u);
        }
        sample = static_cast<std::int16_t>(std::clamp(sum,-32768,32767));
    }
    return result;
}

bool Mixer::ambient(PcmBlock& block,const model::WeatherBank& bank,const model::WeatherFrame& f,
                    double speed,bool cabin) noexcept {
    using namespace model;
    if (f.tick<=weather_tick_ || !std::isfinite(speed)) return false;
    weather_tick_=f.tick;
    weather_[rainfall].playing=weather_[gust].playing=true;
    if (f.thunder) weather_[thunderclap]={0,true};
    if (f.swipe) weather_[blade]={0,true};
    const double outside=cabin ? .55 : 1.;
    const double gain[]={.36*f.rain*outside,
        f.shelter ? 0. : .21*outside*std::min(1.,std::abs(f.wind)+std::abs(speed)/42.),
        .61*outside,cabin ? .44 : .15};
    bool audible=false;
    for (auto& sample:block) {
        int added=0;
        for (unsigned i=0;i<weather_.size();++i) {
            auto& v=weather_[i];
            const auto& clip=bank.clips[i];
            if (!v.playing || clip.pcm.empty()) continue;
            const auto length=std::uint64_t(clip.pcm.size())*sample_rate;
            if (v.phase>=length) {
                if (i>=thunderclap) { v.playing=false; continue; }
                v.phase%=length;
            }
            added+=static_cast<int>(gain[i]*clip.pcm[static_cast<std::size_t>(v.phase/sample_rate)]);
            v.phase+=clip.rate;
        }
        audible|=added!=0;
        sample=static_cast<std::int16_t>(std::clamp(sample+added,-32768,32767));
    }
    return audible;
}

template<unsigned N>
bool SampleQueue<N>::send(const Block& block) noexcept {
    const auto w = write_.load(std::memory_order_relaxed);
    if (w-read_.load(std::memory_order_acquire) > capacity-block.size()) return false;
    for (unsigned i = 0; i < block.size(); ++i) pcm_[(w+i)%capacity] = block[i];
    write_.store(w+static_cast<unsigned>(block.size()),std::memory_order_release);
    return true;
}

template<unsigned N>
void SampleQueue<N>::receive(std::uint8_t* output, std::size_t bytes) noexcept {
    const auto r = read_.load(std::memory_order_relaxed);
    const auto count = std::min<std::size_t>(bytes/(2*N)*N,write_.load(std::memory_order_acquire)-r);
    const auto first = std::min<std::size_t>(capacity-r%capacity,count);
    std::memcpy(output,pcm_.data()+r%capacity,first*2);
    std::memcpy(output+first*2,pcm_.data(),(count-first)*2);
    if (bytes > count*2) {
        std::memset(output+count*2,0,bytes-count*2);
        underruns_.fetch_add(1,std::memory_order_relaxed);
    }
    read_.store(r+static_cast<unsigned>(count),std::memory_order_release);
}

template class SampleQueue<1>;
template class SampleQueue<2>;
} // namespace reht2::presentation
