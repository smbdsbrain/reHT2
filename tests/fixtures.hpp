#pragma once

#include "check.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

// Synthetic little-endian inputs, independent of production offsets and parsers.
namespace fixture {

using Bytes = std::vector<std::uint8_t>;

inline void put(Bytes& b, std::size_t offset, std::uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        b.at(offset + i) = static_cast<std::uint8_t>(value >> (8 * i));
    }
}

inline void put_float(Bytes& b, std::size_t offset, float f) {
    std::uint32_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    put(b, offset, bits);
}

inline Bytes tech(std::uint32_t count = 1) {
    Bytes b(224205);
    put(b, 0, 13);
    std::memcpy(b.data() + 4, ".\\truck2.tch", 13);
    put(b, 17, 0x12345678);
    put(b, 21, 2416);
    put(b, 25, count);
    for (std::size_t i = 33; i <= 53; i += 4) put(b, i, count);

    for (std::uint32_t i = 0; i < count; ++i) {
        const auto start = 57 + 2416 * i;
        put_float(b, start + 96, 1234.5f + static_cast<float>(i));
        put_float(b, start + 100, 0.5f);
        put_float(b, start + 104, 0.25f);
        put(b, start + 144, 6);
        put_float(b, start + 172, 0.125f);
        put_float(b, start + 176, 0.375f);
        put_float(b, start + 192, 725.5f);
        put_float(b, start + 196, 1.25f);
        put_float(b, start + 200, 4000.f);
        put_float(b, start + 204, 4.5f);
        put_float(b, start + 208, -5.f);
        for (unsigned j = 2; j < 15; ++j) put_float(b, start + 208 + 4 * j, 16.f - static_cast<float>(j));
        put_float(b, start + 268, 25.f);
        std::memcpy(b.data() + start + 2272, "Prototype", 9);
        std::memcpy(b.data() + start + 2342, "Test_A", 6);
        b[start + 2347] = static_cast<std::uint8_t>('A' + i % 26);
        if (i >= 26) b[start + 2348] = static_cast<std::uint8_t>('0' + i / 26);
        put(b, start + 2376, 3);
    }
    return b;
}

inline void append(Bytes& dest, const Bytes& src) {
    dest.insert(dest.end(), src.begin(), src.end());
}

inline Bytes word(std::uint32_t value) {
    Bytes b(4);
    put(b, 0, value);
    return b;
}

inline void number(Bytes& dest, double f) {
    std::uint64_t bits;
    std::memcpy(&bits, &f, sizeof(bits));
    append(dest, word(static_cast<std::uint32_t>(bits)));
    append(dest, word(static_cast<std::uint32_t>(bits >> 32)));
}

inline Bytes block(std::string_view tag, const Bytes& body) {
    CHECK(tag.size() == 4);
    Bytes b(8 + body.size());
    std::copy(tag.begin(), tag.end(), b.begin());
    put(b, 4, static_cast<std::uint32_t>(body.size()));
    std::copy(body.begin(), body.end(), b.begin() + 8);
    while (b.size() % 4) b.push_back(0xcc); // Padding is outside the payload.
    return b;
}

inline Bytes point(double x) {
    Bytes b;
    for (double d : {x, -2.0, 3.5}) number(b, d);
    return b;
}

inline Bytes way(bool extras = true, double start = 1, double end = 4) {
    Bytes node = block("NNAM", {'P', 0});
    append(node, block("POSN", point(1)));
    if (extras) {
        Bytes orientation;
        for (int i = 0; i < 12; ++i) number(orientation, i + 0.25);
        append(node, block("ORTN", orientation));
    }
    append(node, block("FLAG", word(0x10203040)));

    Bytes attr = word(6);
    number(attr, 0.75);
    append(attr, word(2));
    Bytes segment = block("ATTR", attr);
    if (extras) append(segment, block("RTEN", {'X', '0', '0', '2', 0}));
    Bytes width;
    number(width, 10.5);
    number(width, 11.25);
    append(segment, block("WDTH", width));
    Bytes points = word(2);
    append(points, point(start));
    append(points, point(end));
    append(segment, block("VDAT", points));

    Bytes room = block("RNAM", {'R', '"', '\\', 0});
    append(room, block("RNOD", node));
    append(room, block("RSEG", segment));
    Bytes root = block("MNAM", {'z', 'x', 0});
    append(root, block("GDAT", block("GROM", room)));
    return block("WTWR", root);
}

inline std::size_t find(const Bytes& b, std::string_view tag) {
    const auto it = std::search(b.begin(), b.end(), tag.begin(), tag.end());
    CHECK(it != b.end());
    return static_cast<std::size_t>(it - b.begin());
}

} // namespace fixture
