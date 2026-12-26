#include "store.hpp"

#include <reht2/assets/catalog.hpp>

using namespace reht2;
using namespace fixture;

static assets::Catalog load(const Store& store) {
    auto result = assets::load_catalog(store);
    CHECK(std::holds_alternative<assets::Catalog>(result));
    return std::get<assets::Catalog>(std::move(result));
}

static base::Diagnostic invalid(const Store& store, std::string_view profile = assets::profile) {
    auto result = assets::load_catalog(store, profile);
    const auto* e = std::get_if<base::Diagnostic>(&result);
    CHECK(e && !e->field.empty() && !e->path.empty() && !e->reason.empty());
    return *e;
}

int main() {
    const auto clash = ports::ResourceIndex::build({"Env/Test.way", "ENV\\test.WAY"});
    const auto* e = std::get_if<base::Diagnostic>(&clash);
    CHECK(e && e->reason == "ambiguous_path" && e->path == "ENV\\test.WAY" && e->other_path == "Env/Test.way");
    Store a({{"Vehicle.Tech", tech()}, {"ENV/ZX.Way", way()}, {"env/dir/skipped.way", {}}, {"king.exe", {}}});
    CHECK(*a.index().find("env\\ZX.WAY") == "ENV/ZX.Way");
    for (const auto* path : {"", "/", "../a", "C:/bad", "env/./x", "env//x", "env/../x",
                             "env\\..\\x", "\\\\server\\x", "x:y", "/env/zx.way", "env/zx.way."}) {
        CHECK(std::holds_alternative<base::Diagnostic>(ports::ResourceIndex::build({path})));
        CHECK(!a.open(path));
    }
    const auto first = load(a);
    CHECK(first.maps.size() == 1 && first.maps.front().path == "env/zx.way");
    CHECK(first.vehicles.size() == 1 && first.bounds[0] == 1 && first.timestamp == 0x12345678);
    const auto& v = first.vehicles[0];
    CHECK(v.key == "Test_A" && v.name == "Prototype" && v.slot == 0);
    CHECK(v.mass_kg == 1234.5f && v.wheel_radius_m == 0.5f && v.wheel_aux_raw == 0.25f);
    CHECK(v.num_gear_raw == 6 && v.final_drive == 4.5f && v.peak_rev_s == 25);
    CHECK(v.max_torque_nm == 725.5f && v.engine_brake_raw == 1.25f && v.brake_power_raw == 4000);
    CHECK(v.roll_speed_factor_raw == 0.125f && v.air_drag_raw == 0.375f && v.trailer_type_raw == 3);
    CHECK(v.ratios[0] == -5 && v.ratios[1] == 0);
    for (unsigned i = 2; i < 15; ++i) CHECK(v.ratios[i] == 16.f - static_cast<float>(i));
    const auto graph = assets::check_connectivity(first);
    CHECK(graph.vertices == 2 && graph.components == 1 && graph.attached_nodes == 1);
    CHECK(graph.route_labels.at("X002") == 1 && graph.unresolved.size() == 1);
    const auto& ref = graph.unresolved[0];
    CHECK(ref.last && ref.offset == find(way(), "RSEG") && ref.path == "env/zx.way" && ref.room == "R\"\\");

    // Same path and size, different bytes. Separate stores, independent load order.
    const Store b({{"vehicle.tech", tech()}, {"env/zx.way", way(true, 1, 5)}});
    const auto other = load(b);
    CHECK(first.dataset_id != other.dataset_id && first.tech_key == other.tech_key);
    CHECK(first.maps.front().cache_key != other.maps.front().cache_key);
    CHECK(load(b).dataset_id == other.dataset_id && load(a).dataset_id == first.dataset_id);
    auto changed = tech();
    changed.back() ^= 1;
    const auto third = load(Store({{"vehicle.tech", changed}, {"env/zx.way", way()}}));
    CHECK(third.tech_key != first.tech_key && third.dataset_id != first.dataset_id);
    CHECK(third.maps.front().cache_key == first.maps.front().cache_key);
    const auto same = load(Store({{"vehicle.tech", tech()}, {"env/zx.way", way()}}));
    CHECK(same.dataset_id == first.dataset_id);

    // Merge exact endpoints across file boundaries. Close but unequal points stay separate.
    auto joined = load(Store({{"vehicle.tech", tech()}, {"env/bb.way", way(false, 4, 5)},
                              {"env/aa.way", way()}, {"env/cc.way", way(false, 5.000001, 6)}}));
    CHECK(joined.maps.front().path == "env/aa.way");
    auto links = assets::check_connectivity(joined);
    CHECK(links.vertices == 5 && links.components == 2 && links.unresolved.size() == 3);
    CHECK(links.unresolved.front().path == "env/bb.way" && links.unresolved.front().last);

    CHECK(invalid(a, "Steam").reason == "unsupported_profile");
    CHECK(invalid(Store({{"vehicle.tech", tech()}})).field == "maps");
    CHECK(invalid(Store({{"env/aa.way", way()}})).path == "vehicle.tech");
    CHECK(invalid(Store({{"vehicle.tech", tech()}, {"env/aa.way", way()}, {"env/zz.way", {1}}})).path == "env/zz.way");
    CHECK(invalid(Store({{"vehicle.tech", tech()}, {"env/zx.way", Bytes(1024 * 1024 + 1)}})).reason == "limit_exceeded");
    auto duplicate = tech(2);
    duplicate[57 + 2416 + 2347] = 'A';
    CHECK(invalid(Store({{"vehicle.tech", duplicate}, {"env/zx.way", way()}})).reason == "duplicate_key");
}
