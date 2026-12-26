#pragma once
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace reht2::model {
// Each cell has a metric row followed by the glyph. The renderer does not
// need the input palette, file layout, or the host's character encoding.
struct BitmapFont {
    unsigned width=0,height=0;
    std::array<std::uint8_t,256> start{},advance{};
    std::vector<std::uint32_t> ink;
    bool cyrillic=false;
    bool valid() const noexcept { return width && width<=32 && height && ink.size()==256*height; }
    unsigned code(unsigned cp) const noexcept {
        if (cp>=32 && cp<127) return cp;
        if (cyrillic) {
            if (cp==0x401) return 168;
            if (cp==0x451) return 184;
            if (cp>=0x410 && cp<=0x44f) return cp-0x410+192;
        } else if (cp>=160 && cp<=255) return cp;
        return '?';
    }
    unsigned measure(std::string_view text) const noexcept {
        unsigned widest=0,current=0;
        for (const char v:text) {
            const auto c=static_cast<unsigned char>(v);
            if (c=='\n') { if (current>widest) widest=current; current=0; }
            else current+=advance[c];
        }
        return current>widest ? current : widest;
    }
};
} // namespace reht2::model
