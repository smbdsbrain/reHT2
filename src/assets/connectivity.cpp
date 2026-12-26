#include <reht2/assets/catalog.hpp>

#include <utility>

namespace reht2::assets {
namespace {

struct Vertex {
    std::size_t id;
    std::size_t degree = 0;
    bool named = false;
};

// One set per connected component of the undirected endpoint graph.
class Components {
public:
    std::size_t add() {
        const auto id = parent_.size();
        parent_.push_back(id);
        return id;
    }

    bool join(std::size_t a, std::size_t b) {
        a = root(a);
        b = root(b);
        parent_[a] = b;
        return a != b;
    }

private:
    std::size_t root(std::size_t id) {
        while (parent_[id] != id) {
            parent_[id] = parent_[parent_[id]];
            id = parent_[id];
        }
        return id;
    }

    std::vector<std::size_t> parent_;
};

} // namespace

Connectivity check_connectivity(const Catalog& catalog) {
    Connectivity check;
    std::map<formats::Point, Vertex> endpoints;
    Components sets;
    auto visit = [&](const formats::Point& point) {
        auto [it, added] = endpoints.try_emplace(point, Vertex{});
        auto& vertex = it->second;
        if (added) {
            vertex.id = sets.add();
            ++check.components;
        }
        ++vertex.degree;
        return vertex.id;
    };
    for (const auto& map : catalog.maps) {
        for (const auto& room : map.way.rooms) {
            for (const auto& seg : room.segments) {
                const auto a = visit(seg.points.front());
                const auto b = visit(seg.points.back());
                if (sets.join(a, b)) --check.components;
                if (seg.route) ++check.route_labels[*seg.route];
            }
        }
    }
    check.vertices = endpoints.size();
    for (const auto& map : catalog.maps) {
        for (const auto& room : map.way.rooms) {
            for (const auto& node : room.nodes) {
                const auto it = endpoints.find(node.position);
                if (it != endpoints.end()) {
                    it->second.named = true;
                    ++check.attached_nodes;
                }
            }
        }
    }
    // Emit in source order, preserving a location even for unnamed terminal points.
    for (const auto& map : catalog.maps) {
        for (const auto& room : map.way.rooms) {
            for (const auto& seg : room.segments) {
                for (bool last : {false, true}) {
                    const auto& v = endpoints.at(last ? seg.points.back() : seg.points.front());
                    if (v.degree == 1 && !v.named) {
                        check.unresolved.push_back({map.path, room.name, seg.offset, last});
                    }
                }
            }
        }
    }
    return check;
}

} // namespace reht2::assets
