#include <reht2/session/audio_profile.hpp>
#include <cstring>

namespace reht2::session {
namespace {
std::uint32_t check(const std::uint8_t* p) noexcept {
    std::uint32_t h=2166136261u;
    for (unsigned i=0;i<AudioProfile::file_size-4;++i) h=(h^p[i])*16777619u;
    return h;
}
}
std::vector<std::uint8_t> AudioProfile::save(const model::AudioState& s) {
    if (!s.valid()) return {};
    std::vector<std::uint8_t> b{'R','H','T','A'};
    auto put=[&](std::uint32_t n) {
        for (unsigned i=0;i<4;++i) b.push_back(static_cast<std::uint8_t>(n>>(i*8)));
    };
    put(1);
    for (auto v:s.levels) put(v);
    put(s.key); put(s.index);
    put(std::uint32_t(s.phase)); put(std::uint32_t(s.phase>>32));
    put(s.playing ? 1 : 0);
    put(check(b.data()));
    return b;
}

std::optional<model::AudioState> AudioProfile::load(base::ByteView bytes) noexcept {
    if (!bytes.data || bytes.size!=file_size || std::memcmp(bytes.data,"RHTA",4)) return {};
    base::Reader r({bytes.data+4,bytes.size-4});
    if (r.u32_le()!=1u) return {};
    model::AudioState s;
    for (auto& level:s.levels) level=*r.u32_le();
    s.key=*r.u32_le();
    s.index=*r.u32_le();
    s.phase=*r.u64_le();
    const auto playing=*r.u32_le();
    if (playing>1 || !s.valid() || r.u32_le()!=check(bytes.data)) return {};
    s.playing=playing!=0;
    return s;
}
} // namespace reht2::session
