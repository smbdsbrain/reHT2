#include <reht2/assets/catalog.hpp>
#include <reht2/assets/fingerprint.hpp>

#include <set>
#include <utility>

namespace reht2::assets {
namespace {

std::uint64_t resource_key(std::string_view path, base::ByteView bytes) {
    Fingerprint key;
    key.field("reht2-decoder-1");
    key.field(profile);
    key.field(path);
    for (std::size_t i = 0; i < bytes.size; ++i) key.byte(bytes.data[i]);
    return key.value();
}

bool is_way(std::string_view path) {
    return path.size() > 8 && path.substr(0, 4) == "env/" &&
           path.find('/', 4) == path.npos && path.substr(path.size() - 4) == ".way";
}

model::VehicleSpec vehicle(std::uint32_t slot, const formats::Tech& table) {
    const auto& t = table.records[slot];
    // TECH bounds are exclusive. A tractor on its own has no loadable body.
    const auto body = slot < table.bounds[0] ? model::Body::car :
                      slot < table.bounds[1] ? model::Body::truck : model::Body::none;
    return {slot, t.name, t.car_node, t.mass, t.wheel_radius, t.wheel_aux, t.num_gear,
            t.roll_speed_factor, t.air_drag, t.max_torque, t.engine_brake, t.brake_power,
            t.final_drive, t.ratios, t.torque_speed, t.trailer_type, body,
            {t.payload_kg, static_cast<double>(t.body_height_m) * t.floor_m2},
            t.tank_l, t.full_load_s, t.hub_span_m, model::TrailerBody::none, t.ai_cost_factor};
}

class Loader {
public:
    explicit Loader(const ports::IReadStore& store) : store_(store) {}

    base::Result<Catalog> load() {
        Catalog result{};
        const std::string path(tech_path);
        if (!store_.index().find(path)) return base::Diagnostic{path, 0, "resource", "missing"};
        auto tech = formats::parse_tech(path, read(path, formats::Tech::size, result.tech_key));
        if (auto* error = std::get_if<base::Diagnostic>(&tech)) return *error;
        const auto& table = std::get<formats::Tech>(tech);
        result.timestamp = table.timestamp;
        result.bounds = table.bounds;
        std::set<std::string> keys;
        for (const auto& record : table.records) {
            const auto slot = result.vehicles.size();
            if (!keys.insert(record.car_node).second) {
                const auto offset = formats::Tech::header + slot * formats::Tech::stride + 2342;
                return base::Diagnostic{path, offset, "car_node", "duplicate_key"};
            }
            result.vehicles.push_back(vehicle(static_cast<std::uint32_t>(slot), table));
        }

        for (const auto& entry : store_.index().names()) {
            const auto& name = entry.first;
            if (!is_way(name)) continue;
            if (result.maps.size() >= 512) return base::Diagnostic{name, 0, "maps", "limit_exceeded"};
            std::uint64_t key;
            auto way = formats::parse_way(name, read(name, formats::Way::max_bytes, key));
            if (auto* error = std::get_if<base::Diagnostic>(&way)) return *error;
            result.maps.push_back({name, key, std::get<formats::Way>(std::move(way))});
        }
        if (result.maps.empty()) return base::Diagnostic{"env/*.way", 0, "maps", "missing"};
        result.dataset_id = manifest_.value();
        return result;
    }

private:
    // The returned view lasts until the next read. All parsed strings and arrays are owned.
    base::ByteView read(const std::string& path, std::size_t limit, std::uint64_t& key) {
        auto source = store_.open(path);
        if (!source) throw base::Diagnostic{path, 0, "resource", "open_failed"};
        if (source->size() > remaining_) throw base::Diagnostic{path, 0, "dataset", "limit_exceeded"};
        const auto error = ports::read_all(*source, limit, buffer_);
        if (error != ports::IoError::none) {
            const auto* reason = error == ports::IoError::too_large ? "limit_exceeded" :
                                 error == ports::IoError::out_of_memory ? "out_of_memory" : "read_failed";
            throw base::Diagnostic{path, 0, "resource", reason};
        }
        remaining_ -= buffer_.size();
        const base::ByteView bytes{buffer_.data(), buffer_.size()};
        key = resource_key(path, bytes);
        manifest_.word(key);
        return bytes;
    }

    const ports::IReadStore& store_;
    ports::ByteBuffer buffer_;
    std::size_t remaining_ = 8 * 1024 * 1024;
    Fingerprint manifest_;
};

} // namespace

base::Result<Catalog> load_catalog(const ports::IReadStore& store, std::string_view requested) {
    if (requested != profile) return base::Diagnostic{".", 0, "profile", "unsupported_profile"};
    try {
        return Loader(store).load();
    } catch (const base::Diagnostic& error) {
        return error;
    }
}

} // namespace reht2::assets
