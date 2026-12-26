#include "fixtures.hpp"

#include <reht2/formats/tech.hpp>

#include <type_traits>

using namespace reht2;
using namespace fixture;

static_assert(std::is_same_v<decltype(formats::TechRecord::num_gear), std::uint32_t>);

static base::Diagnostic invalid(const Bytes& bytes) {
    auto parsed = formats::parse_tech("vehicle.tech", {bytes.data(), bytes.size()});
    const auto* error = std::get_if<base::Diagnostic>(&parsed);
    CHECK(error && error->path == "vehicle.tech" && !error->field.empty() && !error->reason.empty());
    CHECK(error->offset <= bytes.size());
    return *error;
}

int main() {
    const auto bytes = tech(2);
    const auto result = formats::parse_tech("vehicle.tech", {bytes.data(), bytes.size()});
    const auto* t = std::get_if<formats::Tech>(&result);
    CHECK(t && t->timestamp == 0x12345678 && t->records.size() == 2);
    static_assert(formats::Tech::slots == 80 && formats::Tech::stride == 2416);
    static_assert(formats::Tech::tail == 30868 && formats::Tech::header == 57);
    for (const auto bound : t->bounds) CHECK(bound == 2);
    CHECK(t->records[0].mass == 1234.5f && t->records[1].mass == 1235.5f);
    CHECK(t->records[0].name == "Prototype" && t->records[1].car_node == "Test_B");

    // Every possible cut through header, both records, unused slots and suffix.
    for (std::size_t cut = 0; cut < bytes.size(); ++cut) {
        auto parsed = formats::parse_tech("t", {bytes.data(), cut});
        auto* e = std::get_if<base::Diagnostic>(&parsed);
        CHECK(e && e->offset == cut && e->path == "t" && !e->field.empty() && e->reason == "truncated");
    }
    CHECK(std::holds_alternative<base::Diagnostic>(formats::parse_tech("t", {nullptr, bytes.size()})));

    const auto mutate = [&](std::size_t at, std::uint32_t value, const char* field) {
        auto b = bytes;
        put(b, at, value);
        const auto e = invalid(b);
        CHECK(e.field == field && e.offset == at);
    };
    mutate(0, 0xffffffffu, "source_length");
    mutate(4, 0, "source_name");
    mutate(21, 2415, "stride");
    mutate(25, 81, "active");
    mutate(25, 0, "active");
    mutate(29, 1, "reserved");
    mutate(33, 3, "bounds");
    mutate(37, 1, "bounds");
    mutate(53, 1, "active_copy");
    mutate(57 + 96, 0x7fc00000, "mass");
    mutate(57 + 100, 0, "wheel_radius");
    mutate(57 + 144, 15, "num_gear");
    mutate(57 + 144, 0x40c00000, "num_gear"); // float 6.0 is not u32 6.
    mutate(57 + 2416 + 144, 1, "num_gear");
    mutate(57 + 264, 0x7f800000, "ratios");
    mutate(57 + 2272, 0, "name");
    mutate(57 + 2 * 2416, 1, "unused_slot");
    auto b = bytes;
    put(b,57+112,0xffc00000); // trailer
    CHECK(std::holds_alternative<formats::Tech>(formats::parse_tech("t",{b.data(),b.size()})));
    put(b,57+2376,0);
    CHECK(invalid(b).field=="full_load_s");
    put(b,57+112,0x44480000);
    CHECK(invalid(b).field=="fuel");
    put(b,57+108,0x437f0001);
    auto powered=formats::parse_tech("t",{b.data(),b.size()});
    const auto& spec=std::get<formats::Tech>(powered).records.front();
    CHECK(spec.full_load_s==800 && spec.tank_l==255.0000152587890625);
    b=bytes;
    b.push_back(0);
    CHECK(invalid(b).field == "size");
    b = bytes;
    std::memset(b.data() + 57 + 2342, 'x', 30);
    CHECK(invalid(b).field == "car_node");
    b = bytes;
    put(b, 57 + 144, 14);
    auto max = formats::parse_tech("t", {b.data(), b.size()});
    CHECK(std::get<formats::Tech>(max).records[0].num_gear == 14);
    auto full = tech(80);
    auto all = formats::parse_tech("t", {full.data(), full.size()});
    CHECK(std::get<formats::Tech>(all).records.size() == 80);
}
