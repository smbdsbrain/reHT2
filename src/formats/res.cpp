#include <reht2/formats/scene.hpp>
#include <reht2/formats/detail/cursor.hpp>

#include <charconv>
#include <set>
#include <string_view>
#include <utility>

namespace reht2::formats {
namespace {

class ArchiveReader final : public detail::Cursor {
public:
    using Cursor::Cursor;

    Res parse(bool interface_archive=false) {
        Res out;
        std::set<std::string> seen;
        while (r.remaining()) {
            const auto start = r.offset();
            const auto title = token();
            const auto split = title.find(' ');
            if (split == std::string::npos) fail(start, "section", "invalid_header");
            const auto type = title.substr(0, split);
            const auto* end = title.data() + title.size();
            std::uint32_t n = 0;
            const auto parsed = std::from_chars(title.data() + split + 1, end, n);
            if (parsed.ec != std::errc{} || parsed.ptr != end || n > 4096)
                fail(start + split + 1, "section.count", "invalid_count");
            if (!seen.insert(type).second) fail(start, "section", "duplicate");
            if (type == "MATERIALS" || type == "COLORS" || type == "SOUNDS") {
                for (std::uint32_t i = 0; i < n; ++i) {
                    auto value = token();
                    if (type == "MATERIALS") out.materials.push_back(std::move(value));
                    if (type == "COLORS") out.colors.push_back(shade(value));
                }
            } else if (type == "TEXTUREFILES" || type == "MASKFILES" || type == "PALETTEFILES" ||
                       type == "SOUNDFILES" || type == "BACKFILES") {
                for (std::uint32_t i = 0; i < n; ++i) {
                    auto label = token();
                    const auto size = word("file.size");
                    const auto offset = r.offset();
                    take(size, "file.data");
                    auto& group=type=="TEXTUREFILES" ? out.textures : type=="MASKFILES" ? out.masks :
                        type=="SOUNDFILES" ? out.sounds : type=="PALETTEFILES" ? out.palettes : out.backgrounds;
                    group.push_back({std::move(label),offset,size});
                }
            } else fail(start, "section", "unsupported");
        }
        if (!seen.count("TEXTUREFILES") || (interface_archive ? out.textures.empty() : out.materials.empty())) error("sections", "incomplete");
        return out;
    }

private:
    std::string token() {
        std::string result;
        while (const auto c = r.u8()) {
            if (!*c && !result.empty()) return result;
            if (*c < 32 || *c > 126 || result.size() >= 1024) fail(r.offset() - 1, "token", "invalid_ascii");
            result.push_back(static_cast<char>(*c));
        }
        error("token", "missing_terminator");
    }

    std::uint8_t shade(std::string_view text) const {
        if (text == "1.000") return 255;
        if (text.size() != 5 || text.substr(0, 2) != "0." || text.find_first_not_of("0123456789", 2) != text.npos)
            fail(r.offset() - text.size() - 1, "color", "invalid_value");
        const int value = (text[2] - '0') * 100 + (text[3] - '0') * 10 + (text[4] - '0');
        return static_cast<std::uint8_t>((value * 255 + 500) / 1000);
    }
};

} // namespace

base::Result<Res> parse_package(const std::string& path,base::ByteView data) {
    try { return ArchiveReader(path,base::Reader(data)).parse(true); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<Res> parse_res(const std::string& path, base::ByteView data) {
    try { return ArchiveReader(path, base::Reader(data)).parse(); }
    catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::formats
