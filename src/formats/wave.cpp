#include <reht2/formats/wave.hpp>
#include <reht2/formats/detail/cursor.hpp>

#include <algorithm>
#include <charconv>
#include <optional>

namespace reht2::formats {
namespace {

class WaveReader final : public detail::Cursor {
public:
    using Cursor::Cursor;

    Wave decode() {
        magic("RIFF");
        const auto size = word("riff.length");
        if (size != r.remaining()) error("riff.length","size_mismatch");
        magic("WAVE");
        magic("fmt ");
        const auto fmt=word("fmt.length");
        if (fmt!=16 && fmt!=18) error("fmt.length","unsupported_length");
        if (r.u16_le() != 1) error("fmt.codec","expected_pcm");
        const auto channels = r.u16_le().value_or(0);
        const auto rate = word("fmt.rate");
        const auto bytes_per_second = word("fmt.bytes");
        const auto stride = r.u16_le().value_or(0);
        const auto bits = r.u16_le().value_or(0);
        if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) ||
            rate < 8000 || rate > 96000 || stride != channels*(bits/8) ||
            bytes_per_second != rate*stride) error("fmt","unsupported_layout");
        if (fmt==18 && r.u16_le()!=0) error("fmt","unsupported_extension");
        // Some PCM files in the GOG catalog have a fact count and a LIST.
        // Voice samples can end in a PAD chunk, even after odd-sized PCM.
        auto tag=[&](const char* id) {
            auto peek=r;
            for (unsigned i=0;i<4;++i) if (peek.u8()!=static_cast<unsigned char>(id[i])) return false;
            r=peek;
            return true;
        };
        std::optional<std::uint32_t> frames;
        if (tag("fact")) {
            expect(4,"fact.length");
            frames=word("fact.frames");
        }
        magic("data");
        const auto bytes = word("data.length");
        if (!bytes || bytes>262144 || bytes%stride || (frames && *frames!=bytes/stride))
            error("data","invalid_size");
        auto pcm=section(bytes,"data");
        if ((bytes&1u) && r.remaining()) {
            auto peek=r;
            if (peek.u8()==0) r=peek;
        }
        if (tag("LIST") || tag("PAD ")) {
            const auto length=word("metadata.length");
            take(length,"metadata");
            if (length&1u) take(1,"metadata.pad");
        }
        if (r.remaining()) error("data","trailing_bytes");
        r=pcm;
        Wave out{rate,{}};
        out.mono.reserve(bytes/stride);
        for (std::uint32_t at=0;at<bytes;at+=stride) {
            int sum = 0;
            for (unsigned i = 0; i < channels; ++i) {
                if (bits == 8) sum += (static_cast<int>(*r.u8())-128)*256;
                else {
                    const int raw = *r.u16_le();
                    sum += raw < 32768 ? raw : raw-65536;
                }
            }
            out.mono.push_back(static_cast<std::int16_t>(sum/channels));
        }
        return out;
    }

    std::vector<Wave> select(const std::vector<std::string>& labels) {
        if (labels.empty() || labels.size() > 34) error("sound","invalid_selection");
        std::vector<Wave> selected(labels.size());
        std::size_t missing = labels.size();
        for (const std::string title : {"PALETTEFILES ", "SOUNDFILES "}) {
            const auto header = token();
            if (header.compare(0,title.size(),title) != 0) error("sound_table","unexpected_section");
            std::uint32_t files = 0;
            const auto* end = header.data()+header.size();
            const auto result = std::from_chars(header.data()+title.size(),end,files);
            if (result.ec != std::errc{} || result.ptr != end || files > 4096)
                error("sound_table","invalid_count");
            for (std::uint32_t i = 0; i < files; ++i) {
                const auto label = token();
                const auto size = word("sound.length");
                const auto bytes = section(size,"sound.data");
                if (title != "SOUNDFILES ") continue;
                const auto entry = std::find(labels.begin(),labels.end(),label);
                if (entry == labels.end()) continue;
                auto& wave = selected[static_cast<std::size_t>(entry-labels.begin())];
                if (wave.rate) error("sound","duplicate_label");
                wave = WaveReader(path_,bytes).decode();
                if (!--missing) return selected;
            }
        }
        error("sound","missing_label");
    }

private:
    std::string token() {
        std::string text;
        while (const auto c = r.u8()) {
            if (!*c && !text.empty()) return text;
            if (*c < 32 || *c > 126 || text.size() >= 256) error("sound","invalid_token");
            text.push_back(static_cast<char>(*c));
        }
        error("sound","truncated");
    }
};

} // namespace

base::Result<Wave> parse_wave(const std::string& path, base::ByteView bytes) {
    try { return WaveReader(path,base::Reader(bytes)).decode(); }
    catch (const base::Diagnostic& error) { return error; }
}

base::Result<std::vector<Wave>> select_waves(const std::string& path, base::ByteView bytes,
                                            const std::vector<std::string>& labels) {
    try { return WaveReader(path,base::Reader(bytes)).select(labels); }
    catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::formats
