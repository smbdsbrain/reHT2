#include "fixtures.hpp"
#include <reht2/formats/wave.hpp>
#include <reht2/presentation/mixer.hpp>

using namespace fixture;
using namespace reht2;
using namespace reht2::presentation;

int main() {
    // Four integer samples exercise channel conversion and limiting, without any device.
    Bytes wave{'R','I','F','F',40,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
               1,0,2,0,0x22,0x56,0,0,0x44,0xac,0,0,2,0,8,0,'d','a','t','a',4,0,0,0,
               0,255,128,130};
    auto parse = [&] { return formats::parse_wave("x",{wave.data(),wave.size()}); };
    auto audio = std::get<formats::Wave>(parse());
    CHECK(audio.rate == 22050 && audio.mono.size() == 2 && audio.mono[0] == -128 && audio.mono[1] == 256);
    wave[22] = 1;
    wave[34] = 16;
    audio = std::get<formats::Wave>(parse());
    CHECK(audio.mono[0] == -256 && audio.mono[1] == -32128);
    for (std::size_t n=0;n<wave.size();++n)
        CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_wave("x",{wave.data(),n})));
    for (unsigned index : {0u,4u,20u,22u,24u,28u,32u,34u,36u,40u}) {
        wave[index] ^= 0x7f;
        CHECK(std::holds_alternative<base::Diagnostic>(parse()));
        wave[index] ^= 0x7f;
    }
    const char table[] = "PALETTEFILES 0\0SOUNDFILES 1\0test.wav";
    Bytes data(table,table+sizeof(table));
    append(data,word(48));
    append(data,wave);
    const auto selected = formats::select_waves("res",{data.data(),data.size()},{"test.wav"});
    CHECK(std::get<std::vector<formats::Wave>>(selected)[0].mono == audio.mono);
    CHECK(std::holds_alternative<base::Diagnostic>(formats::select_waves("res",{data.data(),data.size()},{"other"})));
    data.pop_back();
    CHECK(std::holds_alternative<base::Diagnostic>(formats::select_waves("res",{data.data(),data.size()},{"test.wav"})));

    model::SoundBank bank;
    for (auto& sample : bank) sample = {sample_rate,{32767,-32768}};
    model::TripState state;
    state.drive.tick = 1;
    state.drive.rpm = 1200;
    state.events = model::shifted | model::honked | model::impact;
    Mixer mixer;
    const auto block = mixer.mix(bank,state);
    CHECK(block[0] == 32767 && block[1] == -32768 && block[2] == 10922);
    CHECK(mixer.mix(bank,state) == PcmBlock{});
    ++state.drive.tick;
    state.events = 0;
    CHECK(mixer.mix(bank,state)[0] == 10922);

    PcmQueue queue;
    PcmBlock copy;
    for (int i=0;i<60;++i) {
        CHECK(queue.send(block));
        queue.receive(reinterpret_cast<std::uint8_t*>(copy.data()),sizeof(copy));
        CHECK(copy == block);
    }
    CHECK(queue.underruns() == 0);
    queue.receive(reinterpret_cast<std::uint8_t*>(copy.data()),sizeof(copy));
    CHECK(copy == PcmBlock{} && queue.underruns() == 1);
    for (int i=0;i<20;++i) CHECK(queue.send(block));
    CHECK(!queue.send(block));
}
