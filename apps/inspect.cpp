#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/dealers.hpp>

#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>

namespace {

using namespace reht2;

std::string quote(std::string_view text) {
    constexpr char hex[] = "0123456789abcdef";
    std::string out = "\"";
    for (char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 32) {
            out += "\\u00";
            out += hex[byte >> 4];
            out += hex[byte & 15];
        } else {
            if (c == '"' || c == '\\') out += '\\';
            out += c;
        }
    }
    out += '"';
    return out;
}

std::string key(std::uint64_t id) {
    std::ostringstream out;
    out << '"' << std::hex << std::setfill('0') << std::setw(16) << id << '"';
    return out.str();
}

template<class Range, class Write>
void array(std::ostream& out, const Range& items, Write write) {
    out << '[';
    bool comma = false;
    for (const auto& item : items) {
        if (comma) out << ',';
        comma = true;
        write(out, item);
    }
    out << ']';
}

void counts(std::ostream& out, const std::map<std::string, std::size_t>& items) {
    out << '{';
    bool comma = false;
    for (const auto& item : items) {
        if (comma) out << ',';
        comma = true;
        out << quote(item.first) << ':' << item.second;
    }
    out << '}';
}

void vehicle(std::ostream& out, const model::VehicleSpec& v) {
    out << "{\"slot\":" << v.slot << ",\"key\":" << quote(v.key)
        << ",\"name\":" << quote(v.name) << ",\"mass_kg\":" << v.mass_kg
        << ",\"wheel_radius_m\":" << v.wheel_radius_m << ",\"wheel_aux_raw\":" << v.wheel_aux_raw
        << ",\"num_gear\":" << v.num_gear_raw << ",\"max_torque_nm\":" << v.max_torque_nm
        << ",\"peak_rev_s\":" << v.peak_rev_s << ",\"final_drive\":" << v.final_drive
        << ",\"roll_speed_factor_raw\":" << v.roll_speed_factor_raw
        << ",\"air_drag_raw\":" << v.air_drag_raw << ",\"engine_brake_raw\":" << v.engine_brake_raw
        << ",\"brake_power_raw\":" << v.brake_power_raw << ",\"trailer_type_raw\":" << v.trailer_type_raw
        << ",\"ratios\":";
    array(out, v.ratios, [](std::ostream& s, float ratio) { s << ratio; });
    out << '}';
}

std::string report(const assets::Catalog& data) {
    const auto graph = assets::check_connectivity(data);
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<float>::max_digits10);
    out << "{\"version\":1,\"profile\":" << quote(assets::profile)
        << ",\"dataset_id\":" << key(data.dataset_id)
        << ",\"tech\":{\"path\":" << quote(assets::tech_path)
        << ",\"cache_key\":" << key(data.tech_key)
        << ",\"active\":" << data.vehicles.size() << ",\"slots\":" << formats::Tech::slots
        << ",\"stride\":" << formats::Tech::stride << ",\"tail_bytes\":" << formats::Tech::tail
        << ",\"timestamp_raw\":" << data.timestamp << ",\"bounds\":";
    array(out, data.bounds, [](std::ostream& s, std::uint32_t n) { s << n; });
    out << ",\"vehicles\":";
    array(out, data.vehicles, vehicle);
    out << "},\"maps\":";
    std::map<std::string, std::size_t> totals;
    array(out, data.maps, [&](std::ostream& s, const assets::RoadMap& map) {
        s << "{\"path\":" << quote(map.path) << ",\"cache_key\":" << key(map.cache_key)
          << ",\"region\":" << quote(map.way.region) << ",\"chunks\":";
        counts(s, map.way.chunks);
        for (const auto& item : map.way.chunks) totals[item.first] += item.second;
        s << '}';
    });
    out << ",\"map_count\":" << data.maps.size() << ",\"totals\":";
    counts(out, totals);
    out << ",\"connectivity\":{\"method\":\"exact_xyz\",\"vertices\":" << graph.vertices
        << ",\"components\":" << graph.components << ",\"attached_nodes\":" << graph.attached_nodes
        << ",\"route_labels\":";
    counts(out, graph.route_labels);
    out << ",\"unresolved\":";
    array(out, graph.unresolved, [](std::ostream& s, const assets::OpenEnd& end) {
        s << "{\"path\":" << quote(end.path) << ",\"room\":" << quote(end.room)
          << ",\"offset\":" << end.offset << ",\"end\":\"" << (end.last ? "last" : "first") << "\"}";
    });
    out << "}}";
    return out.str();
}

void variant_report(const assets::Catalog& data,const assets::Variants& variants) {
    std::cout << "{\"profile\":\"evehicles-v1\",\"tech\":" << key(data.tech_key)
              << ",\"variants\":";
    array(std::cout,variants,[&](std::ostream& out,const model::Variant& v) {
        const auto kind=v.kind==model::VehicleKind::car ? "car" :
                        v.kind==model::VehicleKind::lorry ? "lorry" :
                        v.kind==model::VehicleKind::tractor ? "tractor" : "semitrailer";
        out << "{\"id\":" << v.id << ",\"key\":" << quote(v.key)
            << ",\"slot\":" << v.slot << ",\"node\":" << quote(data.vehicles[v.slot].key)
            << ",\"color\":" << v.color << ",\"category\":" << quote(kind)
            << ",\"price\":" << v.price << ",\"hp\":" << v.horsepower
            << ",\"trucker\":" << v.trucker << ",\"traffic\":" << v.traffic
            << ",\"mafia\":" << v.mafia << ",\"police\":" << v.police
            << ",\"tanker\":" << v.tanker << ",\"trailers\":";
        array(out,v.trailers,[](std::ostream& stream,std::uint32_t id){stream << id;});
        out << '}';
    });
    std::cout << "}\n";
}

void dealer_report(const model::DealerCatalog& catalog) {
    std::cout << "{\"profile\":\"vd-v1\",\"rows\":";
    array(std::cout,catalog.rows,[](std::ostream& out,const model::DealerRow& row) {
        out << "{\"key\":" << quote(row.key) << ",\"label\":" << quote(row.label) << ",\"variant\":";
        if (row.variant) out << *row.variant;
        else out << "null";
        out << '}';
    });
    std::cout << ",\"models\":";
    array(std::cout,catalog.models,[](std::ostream& out,const auto& group) {
        array(out,group,[](std::ostream& os,std::uint32_t id){os << id;});
    });
    std::cout << "}\n";
}

int diagnostic(const base::Diagnostic& error, int status = 1) {
    std::cerr << "{\"version\":1,\"error\":{\"path\":" << quote(error.path)
              << ",\"offset\":" << error.offset << ",\"field\":" << quote(error.field)
              << ",\"reason\":" << quote(error.reason);
    if (!error.other_path.empty()) std::cerr << ",\"other_path\":" << quote(error.other_path);
    std::cerr << "}}\n";
    return status;
}

} // namespace

// Accept native wide paths in the MSVC console runtime without changing the core.
#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    using namespace reht2;
    namespace fs = std::filesystem;
    if (argc == 2 && fs::path(argv[1]) == "--help") {
        std::cout << "Usage: reht2_inspect <root> [--profile " << assets::profile << " | --vehicles EVEHICLES.txt [--dealers VD.txt]]\n";
        return 0;
    }
    const bool dealers=argc==6 && fs::path(argv[4])=="--dealers";
    const bool variants=(argc==4 || dealers) && fs::path(argv[2])=="--vehicles";
    if (!variants && argc != 2 && (argc != 4 || fs::path(argv[2]) != "--profile")) {
        return diagnostic({".", 0, "arguments", "expected_root_and_optional_profile"}, 2);
    }
    const auto profile = !variants && argc == 4 ? fs::path(argv[3]).u8string() : std::string(assets::profile);
    if (profile != assets::profile) return diagnostic({".", 0, "profile", "unsupported_profile"}, 2);

    auto directory = adapters::open_directory(fs::path(argv[1]));
    if (auto* error = std::get_if<base::Diagnostic>(&directory)) return diagnostic(*error);
    const auto& store = std::get<std::unique_ptr<ports::IReadStore>>(directory);
    auto catalog = assets::load_catalog(*store, profile);
    if (auto* error = std::get_if<base::Diagnostic>(&catalog)) return diagnostic(*error);
    if (variants) {
        const auto path=fs::path(argv[3]);
        const auto bytes=adapters::read_file(path,formats::variants_limit);
        const auto& data=std::get<assets::Catalog>(catalog);
        const auto rows=assets::load_variants(path.u8string(),{bytes.data(),bytes.size()},data);
        if (auto* error=std::get_if<base::Diagnostic>(&rows)) return diagnostic(*error);
        const auto& fleet=std::get<assets::Variants>(rows);
        if (dealers) {
            const auto vd=fs::path(argv[5]);
            const auto names=adapters::read_file(vd,formats::dealers_limit);
            const auto table=assets::load_dealers(vd.u8string(),{names.data(),names.size()},fleet);
            if (auto* error=std::get_if<base::Diagnostic>(&table)) return diagnostic(*error);
            dealer_report(std::get<model::DealerCatalog>(table));
        } else variant_report(data,fleet);
        return std::cout ? 0 : 1;
    }
    std::cout << report(std::get<assets::Catalog>(catalog)) << '\n';
    return std::cout ? 0 : 1;
} catch (const std::bad_alloc&) {
    return diagnostic({".", 0, "catalog", "out_of_memory"});
} catch (const std::filesystem::filesystem_error&) {
    return diagnostic({".", 0, "root", "io_error"});
} catch (const std::runtime_error&) {
    return diagnostic({".", 0, "evehicles", "read_failed"});
}
