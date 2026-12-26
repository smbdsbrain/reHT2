#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>

#include <array>
#include <vector>

namespace reht2::formats {

struct TechRecord {
    std::string name;
    std::string car_node;
    float mass;
    float wheel_radius;
    float wheel_aux;
    std::uint32_t num_gear;
    float roll_speed_factor;
    float air_drag;
    float max_torque;
    float engine_brake;
    float brake_power;
    float final_drive;
    std::array<float, 15> ratios;
    float torque_speed;
    std::uint32_t trailer_type;
    float payload_kg{}, body_height_m{}, floor_m2{};
    float tank_l{}, full_load_s{}, hub_span_m{}, ai_cost_factor{};
};

struct Tech {
    static constexpr std::size_t header = 57;
    static constexpr std::size_t stride = 2416;
    static constexpr std::size_t slots = 80;
    static constexpr std::size_t tail = 30868;
    static constexpr std::size_t size = header + slots * stride + tail;

    std::uint32_t timestamp;
    std::array<std::uint32_t, 5> bounds;
    std::vector<TechRecord> records; // Dense active prefix in disk order.
};

[[nodiscard]] base::Result<Tech> parse_tech(const std::string& path, base::ByteView bytes);

} // namespace reht2::formats
