#include "fixtures.hpp"

#include <reht2/formats/way.hpp>

using namespace reht2;
using namespace fixture;

static base::Diagnostic invalid(const Bytes& bytes) {
    auto parsed = formats::parse_way("env/zx.way", {bytes.data(), bytes.size()});
    const auto* error = std::get_if<base::Diagnostic>(&parsed);
    CHECK(error && error->path == "env/zx.way" && !error->field.empty() && !error->reason.empty());
    CHECK(error->offset <= bytes.size());
    return *error;
}

int main() {
    for (bool extras : {true, false}) {
        const auto bytes = way(extras);
        Bytes unaligned{0xff};
        append(unaligned, bytes);
        auto parsed = formats::parse_way("w", {unaligned.data() + 1, bytes.size()});
        const auto* w = std::get_if<formats::Way>(&parsed);
        CHECK(w && w->region == "zx" && w->rooms.size() == 1);
        CHECK(w->chunks.size() == (extras ? 14u : 12u));
        for (const auto& pair : w->chunks) CHECK(pair.second == 1);
        const auto& room = w->rooms.front();
        CHECK(room.name == "R\"\\" && room.nodes.size() == 1 && room.segments.size() == 1);
        const auto& n = room.nodes.front();
        CHECK(n.name == "P" && n.flag == 0x10203040 && n.orientation.has_value() == extras);
        CHECK((n.position == formats::Point{1, -2, 3.5}));
        if (extras) CHECK(n.orientation->front() == 0.25 && n.orientation->back() == 11.25);
        const auto& s = room.segments.front();
        CHECK(s.flags == 6 && s.attribute == 0.75 && s.lanes == 2);
        CHECK(s.width[0] == 10.5 && s.width[1] == 11.25 && s.offset == find(bytes, "RSEG"));
        CHECK(s.route.has_value() == extras);
        if (extras) CHECK(*s.route == "X002");
        CHECK(s.points.size() == 2 && s.points.front() == n.position);
        CHECK((s.points.back() == formats::Point{4, -2, 3.5}));

        for (std::size_t cut = 0; cut < bytes.size(); ++cut) {
            auto result = formats::parse_way("w", {bytes.data(), cut});
            const auto* error = std::get_if<base::Diagnostic>(&result);
            CHECK(error && error->offset <= cut && !error->field.empty() && error->path == "w");
        }
        // Shrink each inner boundary while enclosing file and parent still look intact.
        for (const auto& item : w->chunks) {
            const auto offset = find(bytes, item.first) + 4;
            const auto length = static_cast<std::uint32_t>(bytes[offset] + bytes[offset + 1] * 256u);
            for (std::uint32_t nbytes = 0; nbytes < length; ++nbytes) {
                auto b = bytes;
                put(b, offset, nbytes);
                invalid(b);
            }
            auto b = bytes;
            put(b, offset, 0xffffffffu);
            CHECK(invalid(b).offset == offset);
        }
    }

    auto b = way();
    b.push_back(0);
    CHECK(invalid(b).offset == 4);
    b = way();
    b[0] = 'Z';
    CHECK(invalid(b).reason == "unsupported_profile");
    b = way();
    b.resize(19);
    put(b, 4, 11);
    CHECK(invalid(b).reason == "missing_padding");
    b = way();
    b[find(b, "RNAM") + 11] = '!';
    CHECK(invalid(b).reason == "missing_terminator");
    b = way();
    b[find(b, "NNAM") + 8] = 0x80;
    CHECK(invalid(b).reason == "invalid_ascii");
    b = way();
    const auto attr = find(b, "ATTR") + 20;
    put(b, attr, 0);
    CHECK(invalid(b).offset == attr);
    b = way();
    const auto vdat = find(b, "VDAT") + 8;
    for (auto count : {1u, 3u, 4097u, 0xffffffffu}) {
        put(b, vdat, count);
        CHECK(invalid(b).offset == vdat);
    }
    b = way();
    put(b, vdat + 8, 0x7ff00000);
    CHECK(invalid(b).offset == vdat + 4);

    Bytes nested = block("GROM", {});
    for (int i = 0; i < 100; ++i) nested = block("GROM", nested);
    Bytes room = block("RNAM", {'x', 0});
    append(room, nested);
    Bytes root = block("MNAM", {'z', 'x', 0});
    append(root, block("GDAT", block("GROM", room)));
    CHECK(invalid(block("WTWR", root)).reason == "unexpected_chunk");
    CHECK(invalid(Bytes(1024 * 1024 + 1)).reason == "limit_exceeded");
    CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_way("w", {nullptr, 8})));
}
