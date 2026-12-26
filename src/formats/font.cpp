#include <reht2/formats/font.hpp>
#include <algorithm>

namespace reht2::formats {
std::optional<FontTable> font(base::ByteView data) {
    if (!data.data || data.size>font_limit) return {};
    base::Reader input(data);
    auto h=input.bytes(18);
    if (!h) return {};
    const auto* p=h->data;
    const auto w=unsigned(p[12])+256u*p[13],height=unsigned(p[14])+256u*p[15];
    const unsigned step=p[16]/8;
    const bool indexed=p[1]==1 && p[2]==1 && p[16]==8;
    const unsigned count=p[5]+256u*p[6];
    if (!w || w%16 || w>512 || height%16 || height<32 || height>512 ||
        (p[17]&0xdf) || !input.bytes(p[0])) return {};
    if (indexed) {
        if (p[3] || p[4] || !count || count>256 || p[7]!=24 || !input.table(count,3)) return {};
    } else if (p[1] || p[2]!=2 || p[16]!=16 || count) return {};
    auto bytes=input.bytes(w*height*step);
    if (!bytes) return {};
    if (indexed && count<256 && std::any_of(bytes->data,bytes->data+bytes->size,
                                             [count](auto v){return v>=count;})) return {};
    // The true-colour inputs have a 16-bit pixel-format descriptor after the image.
    if (input.remaining()) {
        auto footer=input.bytes(44);
        if (!footer || indexed || input.remaining()) return {};
        base::Reader tail(*footer);
        if (tail.u32_le()!=0x4d524650u || tail.u32_le()!=28u || !tail.bytes(28) ||
            tail.u32_le()!=0x52444e45u || tail.u32_le()!=0u) return {};
    }
    FontTable face;
    face.width=w/16; face.height=height/16-1;
    face.ink.reserve(256*face.height);
    for (unsigned n=0;n<256;++n) {
        const auto row=[&](unsigned y) {
            const unsigned v=n/16*(face.height+1)+y;
            const auto* src=bytes->data+step*((p[17]&32 ? v : height-v-1)*w+n%16*face.width);
            std::uint32_t bits=0;
            for (unsigned x=0;x<face.width;++x,src+=step)
                if (src[0] || (step==2 && src[1])) bits|=1u<<x;
            return bits;
        };
        auto guide=row(0);
        unsigned x=0;
        while (x<face.width && !(guide&(1u<<x))) ++x;
        face.start[n]=static_cast<std::uint8_t>(x);
        while (x<face.width && (guide&(1u<<x))) ++x;
        face.advance[n]=static_cast<std::uint8_t>(x+1);
        for (unsigned y=1;y<=face.height;++y) face.ink.push_back(row(y));
    }
    return face;
}
} // namespace reht2::formats
