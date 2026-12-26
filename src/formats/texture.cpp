#include <reht2/formats/scene.hpp>
#include <reht2/formats/detail/cursor.hpp>

#include <algorithm>
#include <cstring>

namespace reht2::formats {
namespace {

using Masks = std::array<std::uint32_t, 4>;
constexpr Masks rgb565{0xf800, 0x07e0, 0x001f, 0};
constexpr Masks rgb555{0x7c00, 0x03e0, 0x001f, 0};
constexpr Masks duv{0xff00,0x00ff,0,0};
constexpr Masks argb4444{0x0f00, 0x00f0, 0x000f, 0xf000};
constexpr Masks argb1555{0x7c00, 0x03e0, 0x001f, 0x8000};
// 24/32-bit layouts adapted from tools/res_texture/res_texture.py,
// king_enhanced, Copyright (c) 2026 Alexey Voronov, MIT (packaging/NOTICE.txt).
constexpr Masks rgb888{0xff0000,0xff00,0xff,0};
constexpr Masks argb8888{0xff0000,0xff00,0xff,0xff000000};

std::uint8_t expand(std::uint32_t pixel, std::uint32_t mask) {
    if (!mask) return 255;
    const auto value = pixel & mask;
    return static_cast<std::uint8_t>((value * 255 + mask / 2) / mask);
}

class TextureReader final : public detail::Cursor {
public:
    using Cursor::Cursor;

    Texels decode(bool black_key) {
        const auto start = r.offset();
        const auto* h = take(18, "texture.header").data;
        const auto u16 = [h](int i) { return h[i] + 256u * h[i + 1]; };
        const auto width = u16(12), height = u16(14);
        if (!width || !height || width > 2048 || height > 2048 || (h[17] & 0xd0))
            fail(start + 12, "texture.extent", "unsupported");
        const auto count = width * height;
        const bool indexed = h[0] == 0 && h[1] == 1 && h[2] == 1 && h[16] == 8;
        base::ByteView pixels, palette;
        const auto stride = h[7] / 8u;
        const auto bytes=h[16]/8u;
        Masks masks{};
        if (indexed) {
            if (u16(3) != 0 || !u16(5) || u16(5) > 256 || (h[7] != 24 && h[7] != 32))
                fail(start + 3, "palette", "unsupported");
            palette = take(stride * u16(5), "palette");
            pixels = take(count, "indices");
        } else {
            if ((h[0]!=12 && h[0]!=0) || h[1] || h[2]!=2 ||
                (h[16]!=16 && h[16]!=24 && h[16]!=32))
                fail(start, "texture", "unsupported");
            if (h[0]) {
                magic("LOFF");
                expect(4, "LOFF.length");
                expect(30 + count * bytes, "LOFF.offset");
            }
            pixels=take(count*bytes,"texels");
            masks=h[0] ? trailer(width,height,bytes) : bytes==4 ? argb8888 : bytes==3 ? rgb888 : rgb555;
        }
        finish("texture.end");
        Texels image{width, height, std::vector<std::uint8_t>(count * 4)};
        image.displacement=masks==duv;
        for (std::uint32_t i = 0; i < count; ++i) {
            const auto row = i / width;
            const auto y = h[17] & 32 ? row : height - 1 - row;
            auto* p = &image.rgba[4 * (y * width + i % width)];
            if (indexed) {
                const auto index = pixels.data[i];
                if (index >= u16(5)) fail(start + 18 + palette.size + i, "palette.index", "out_of_range");
                const auto* c = palette.data + index * stride;
                p[0] = c[2]; p[1] = c[1]; p[2] = c[0]; p[3] = stride == 4 ? c[3] : 255;
            } else if (bytes>=3) {
                const auto* c=pixels.data+i*bytes;
                p[0]=c[2]; p[1]=c[1]; p[2]=c[0]; p[3]=masks[3] ? c[3] : 255;
            } else {
                const auto value = pixels.data[2 * i] + 256u * pixels.data[2 * i + 1];
                for (unsigned j = 0; j < 4; ++j) p[j] = expand(value, masks[j]);
            }
            if (black_key && !(p[0] || p[1] || p[2])) p[3] = 0;
        }
        return image;
    }

private:
    Masks trailer(std::uint32_t width, std::uint32_t height,unsigned stride) {
        auto check = r;
        const auto tag = check.bytes(4);
        if (tag && !std::memcmp(tag->data, "LVMP", 4)) {
            magic("LVMP");
            const auto size = word("LVMP.length");
            detail::Cursor mip(path_, section(size, "LVMP"));
            const auto n = mip.count("LVMP.levels", 11);
            width = std::max(1u, width / 2);
            height = std::max(1u, height / 2);
            mip.expect(width, "LVMP.width");
            mip.expect(height, "LVMP.height");
            mip.expect(stride, "LVMP.stride");
            for (std::uint32_t i = 0; i < n; ++i) {
                mip.take(width * height * stride, "LVMP.pixels");
                width = std::max(1u, width / 2);
                height = std::max(1u, height / 2);
            }
            mip.finish("LVMP.end");
            take((4 - size % 4) % 4, "LVMP.padding");
        }
        magic("PFRM");
        const auto bytes = word("PFRM.length");
        if (bytes != 16 && bytes != 28) fail(r.offset() - 4, "PFRM.length", "unsupported");
        Masks masks{};
        for (auto& mask : masks) mask = word("PFRM.mask");
        if (stride>2) {
            if (bytes!=16 || (masks!=rgb888 && !(stride==4 && masks==argb8888)))
                fail(r.offset()-16,"PFRM.mask","unsupported");
        } else if (masks==Masks{} && bytes==28) {
            // Bump textures encode signed displacement in the two extra channels.
            expect(0xff00,"PFRM.du");
            expect(0xff,"PFRM.dv");
            expect(0,"PFRM.luminance");
            masks=duv;
        } else {
            if (masks!=rgb565 && masks!=rgb555 && masks!=argb4444 && masks!=argb1555)
                fail(r.offset()-16,"PFRM.mask","unsupported");
            take(bytes-16,"PFRM.extra");
        }
        magic("ENDR");
        expect(0, "ENDR.length");
        return masks;
    }

};

} // namespace

base::Result<Texels> parse_texture(const std::string& path, base::ByteView archive,
                                  const TextureFile& file, bool black_key) {
    try {
        detail::Cursor source(path, base::Reader(archive));
        source.take(file.offset, "file.offset");
        return TextureReader(path, source.section(file.size, "file.size")).decode(black_key);
    } catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::formats
