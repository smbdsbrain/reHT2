#include <reht2/formats/tech.hpp>
#include <reht2/formats/detail/decode.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace reht2::formats {
namespace {

using base::Reader;

class TechDecoder final : public detail::Decoder {
public:
    using Decoder::Decoder;

    Tech decode(Reader r) const {
        // The entire fixed layout is checked by parse_tech before entering here.
        constexpr char signature[] = ".\\truck2.tch";
        if (r.u32_le() != sizeof(signature)) fail(0, "source_length", "unsupported_profile");
        const auto source = r.bytes(sizeof(signature)).value();
        if (std::memcmp(source.data, signature, sizeof(signature))) {
            fail(4, "source_name", "unsupported_profile");
        }

        Tech tech{};
        tech.timestamp = r.u32_le().value();
        if (r.u32_le() != Tech::stride) fail(21, "stride", "unsupported_profile");
        const auto count = r.u32_le().value();
        if (!count || count > Tech::slots) fail(25, "active", "invalid_count");
        if (r.u32_le() != 0u) fail(29, "reserved", "unsupported_profile");
        std::uint32_t previous = 0;
        for (auto& bound : tech.bounds) {
            bound = r.u32_le().value();
            if (bound < previous || bound > count) fail(r.offset() - 4, "bounds", "invalid_range");
            previous = bound;
        }
        if (previous != count) fail(49, "bounds", "count_mismatch");
        if (r.u32_le() != count) fail(53, "active_copy", "count_mismatch");

        auto table = r.table(Tech::slots, Tech::stride).value();
        tech.records.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            tech.records.push_back(record(table.subreader(Tech::stride).value()));
        }
        while (const auto byte = table.u8()) {
            if (*byte) fail(table.offset() - 1, "unused_slot", "nonzero");
        }
        // The profile requires the full opaque suffix. It is included in the resource key.
        return tech;
    }

private:
    static Reader at(Reader r, std::size_t offset) {
        (void)r.bytes(offset).value();
        return r;
    }

    float number(Reader slot, std::size_t offset, const char* field, bool positive = false) const {
        const auto value = at(slot, offset).f32_le().value();
        if (!std::isfinite(value) || (positive && value <= 0)) {
            fail(slot.offset() + offset, field, "invalid_number");
        }
        return value;
    }

    TechRecord record(Reader r) const {
        TechRecord t{};
        t.mass = number(r, 96, "mass", true);
        t.wheel_radius = number(r, 100, "wheel_radius", true);
        t.wheel_aux = number(r, 104, "wheel_aux");
        t.num_gear = at(r, 144).u32_le().value();
        if (t.num_gear < 2 || t.num_gear >= t.ratios.size()) {
            fail(r.offset() + 144, "num_gear", "out_of_range");
        }
        t.roll_speed_factor = number(r, 172, "roll_speed_factor");
        t.air_drag = number(r, 176, "air_drag");
        t.max_torque = number(r, 192, "max_torque");
        t.engine_brake = number(r, 196, "engine_brake");
        t.brake_power = number(r, 200, "brake_power");
        t.final_drive = number(r, 204, "final_drive", true);
        for (std::size_t i = 0; i < t.ratios.size(); ++i) {
            t.ratios[i] = number(r, 208 + 4 * i, "ratios");
        }
        t.torque_speed = number(r, 268, "torque_speed", true);
        t.payload_kg = number(r, 272, "payload_kg");
        t.body_height_m = number(r, 280, "body_height_m");
        t.floor_m2 = number(r, 284, "floor_m2");
        t.name = name(at(r, 2272).subreader(30).value(), "name", true);
        t.car_node = name(at(r, 2342).subreader(30).value(), "car_node", true);
        t.trailer_type = at(r, 2376).u32_le().value();
        // Unpowered trailers carry a NaN in the time slot.
        if (!t.trailer_type) {
            float left=0,right=0;
            for (std::size_t hub=0;hub<8;++hub) {
                const auto x=number(r,424+12*hub,"hub_x");
                if (std::abs(x)>100) fail(r.offset()+424+12*hub,"hub_x","out_of_range");
                left=std::min(left,x);
                right=std::max(right,x);
            }
            t.hub_span_m=right-left;
            t.ai_cost_factor=number(r,156,"ai_cost_factor");
            if (t.ai_cost_factor<0) fail(r.offset()+156,"ai_cost_factor","invalid_range");
            t.tank_l = number(r, 108, "tank_l");
            t.full_load_s = number(r, 112, "full_load_s");
            if (t.tank_l<0 || t.full_load_s<0 || (t.tank_l==0)!=(t.full_load_s==0))
                fail(r.offset()+108,"fuel","invalid_range");
        }
        return t;
    }
};

} // namespace

base::Result<Tech> parse_tech(const std::string& path, base::ByteView bytes) {
    if (bytes.size < Tech::size) {
        const auto field = bytes.size < Tech::header ? "header" :
                           bytes.size < Tech::size - Tech::tail ? "slots" : "tail";
        return base::Diagnostic{path, bytes.size, field, "truncated"};
    }
    if (bytes.size > Tech::size) return base::Diagnostic{path, Tech::size, "size", "unsupported_profile"};
    if (!bytes.data) return base::Diagnostic{path, 0, "buffer", "invalid_buffer"};
    try {
        return TechDecoder(path).decode(Reader(bytes));
    } catch (const base::Diagnostic& error) {
        return error;
    }
}

} // namespace reht2::formats
