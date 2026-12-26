#include <reht2/formats/way.hpp>
#include <reht2/formats/detail/decode.hpp>

#include <cmath>
#include <cstring>
#include <utility>

namespace reht2::formats {
namespace {

using base::Reader;

// The grammar is acyclic: WTWR -> GDAT -> GROM -> RNOD/RSEG -> leaf.
// An unexpected container cannot increase the call depth.
class WayDecoder final : public detail::Decoder {
public:
    using Decoder::Decoder;

    Way decode(Reader file) {
        auto root = chunk(file, "WTWR");
        finish(file, "WTWR");
        way_.region = name(chunk(root, "MNAM", 3), "MNAM");
        auto data = chunk(root, "GDAT");
        finish(root, "GDAT");
        if (!data.remaining()) fail(data.offset(), "GDAT", "missing_room");
        while (data.remaining()) way_.rooms.push_back(room(chunk(data, "GROM")));
        return std::move(way_);
    }

private:
    static bool next(Reader r, const char* tag) {
        const auto bytes = r.bytes(4);
        return bytes && std::memcmp(bytes->data, tag, 4) == 0;
    }

    void finish(const Reader& r, const char* field) const {
        if (r.remaining()) fail(r.offset(), field, "unexpected_data");
    }

    Reader chunk(Reader& parent, const char* tag, std::size_t fixed = 0) {
        const auto start = parent.offset();
        if (parent.remaining() < 8) fail(start, tag, "truncated_header");
        if (!next(parent, tag)) fail(start, tag, start ? "unexpected_chunk" : "unsupported_profile");
        (void)parent.bytes(4).value();
        const auto length = parent.u32_le().value();
        if ((fixed && length != fixed) || (!start && length != parent.remaining())) {
            fail(start + 4, tag, "invalid_length");
        }
        auto body = parent.subreader(length);
        if (!body) fail(start + 4, tag, "outside_parent");
        if (start) {
            // Padding belongs to the parent, never to the child. No length + pad overflow.
            if (!parent.bytes((4u - length % 4u) % 4u)) fail(parent.offset(), tag, "missing_padding");
            if (++total_ > 32768) fail(start, tag, "chunk_limit");
            ++way_.chunks[tag];
        }
        return *body;
    }

    std::string text(Reader& r, const char* tag) {
        auto body = chunk(r, tag);
        if (body.remaining() > 64) fail(body.offset() - 4, tag, "name_limit");
        return name(body, tag);
    }

    template<std::size_t N>
    std::array<double, N> numbers(Reader& r, const char* field) const {
        std::array<double, N> result{};
        for (auto& value : result) {
            const auto offset = r.offset();
            const auto v = r.f64_le();
            if (!v || !std::isfinite(*v)) fail(offset, field, "invalid_number");
            value = *v;
        }
        return result;
    }

    Node node(Reader r) {
        Node result{};
        result.name = text(r, "NNAM");
        auto position = chunk(r, "POSN", 24);
        result.position = numbers<3>(position, "POSN");
        if (next(r, "ORTN")) {
            auto orientation = chunk(r, "ORTN", 96);
            result.orientation = numbers<12>(orientation, "ORTN");
        }
        result.flag = chunk(r, "FLAG", 4).u32_le().value();
        finish(r, "RNOD");
        return result;
    }

    Segment segment(Reader r) {
        Segment result{};
        result.offset = r.offset() - 8;
        auto attr = chunk(r, "ATTR", 16);
        result.flags = attr.u32_le().value();
        result.attribute = numbers<1>(attr, "ATTR")[0];
        result.lanes = attr.u32_le().value();
        if (!result.lanes || result.lanes > 64) fail(attr.offset() - 4, "ATTR.lanes", "out_of_range");
        if (next(r, "RTEN")) result.route = text(r, "RTEN");
        auto widths = chunk(r, "WDTH", 16);
        result.width = numbers<2>(widths, "WDTH");
        auto data = chunk(r, "VDAT");
        finish(r, "RSEG");
        const auto offset = data.offset();
        const auto count = data.u32_le();
        if (!count || *count < 2 || *count > 4096) fail(offset, "VDAT.count", "out_of_range");
        auto points = data.table(*count, 24);
        if (!points || data.remaining()) fail(offset, "VDAT.count", "size_mismatch");
        result.points.reserve(*count);
        while (points->remaining()) result.points.push_back(numbers<3>(*points, "VDAT.point"));
        return result;
    }

    Room room(Reader r) {
        Room result;
        result.name = text(r, "RNAM");
        if (!r.remaining()) fail(r.offset(), "GROM", "empty_room");
        while (r.remaining()) {
            if (next(r, "RNOD")) result.nodes.push_back(node(chunk(r, "RNOD")));
            else result.segments.push_back(segment(chunk(r, "RSEG")));
        }
        return result;
    }

    Way way_;
    std::size_t total_ = 0;
};

} // namespace

base::Result<Way> parse_way(const std::string& path, base::ByteView bytes) {
    if (bytes.size > Way::max_bytes) return base::Diagnostic{path, 0, "size", "limit_exceeded"};
    if (!bytes.data && bytes.size) return base::Diagnostic{path, 0, "buffer", "invalid_buffer"};
    try {
        return WayDecoder(path).decode(Reader(bytes));
    } catch (const base::Diagnostic& error) {
        return error;
    }
}

} // namespace reht2::formats
