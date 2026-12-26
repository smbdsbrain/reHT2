#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <array>
#include <map>
#include <optional>
#include <vector>

namespace reht2::formats {

using Point = std::array<double, 3>;

struct Node {
    std::string name;
    Point position;
    std::optional<std::array<double, 12>> orientation;
    std::uint32_t flag;
};

struct Segment {
    std::size_t offset; // RSEG tag in the containing file
    std::uint32_t flags;
    double attribute;
    std::uint32_t lanes;
    std::optional<std::string> route;
    std::array<double, 2> width;
    std::vector<Point> points;
};

struct Room {
    std::string name;
    std::vector<Node> nodes;
    std::vector<Segment> segments;
};

struct Way {
    static constexpr std::size_t max_bytes = 1024 * 1024;
    std::string region;
    std::vector<Room> rooms;
    std::map<std::string, std::size_t> chunks; // Descendants of WTWR
};

[[nodiscard]] base::Result<Way> parse_way(const std::string& path, base::ByteView bytes);

} // namespace reht2::formats
