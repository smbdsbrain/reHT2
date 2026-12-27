#include <reht2/adapters/sets.hpp>
#include <reht2/adapters/output.hpp>
#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>

namespace reht2::adapters {
namespace {
using Json = nlohmann::json;

void require(bool ok, const std::string& field) {
    if (!ok) throw std::runtime_error("invalid set.json: " + field);
}

// Named fields have the same unit and range checks as v1. Keep a single decoder
// of the vehicle, route and economy values, including its cross-reference checks.
std::string record(const std::string& kind, const Json& value) {
    static const std::map<std::string,std::vector<std::string>> columns = {
        {"map",{"start_area","finish_area","length_m","width_m","height_m"}},
        {"vehicles",{"id","mass_kg","wheel_radius_mm","torque_nm","brake_power","drive_x100","peak_rev_s","drag_x100","payload_kg","volume_m3","tank_l","full_load_s","reverse_x100","first_x100","second_x100","third_x100"}},
        {"scenario",{"from","to","vehicle","goods","seed","opening"}},
        {"economy",{"id","unit_kg","unit_litres","unit_value","discount_permille","durability_permille","route_m","deadline_m"}},
    };
    const auto found = columns.find(kind);
    require(found!=columns.end() && value.is_object() && value.size()==found->second.size(),kind);
    std::string row;
    for (const auto& column : found->second) {
        const auto& cell = value.at(column);
        require(cell.is_string() || cell.is_number_integer(),column);
        auto token = cell.is_string() ? cell.get<std::string>() : cell.dump();
        require(!token.empty() && token.size()<=128 && token.find_first_of("\t\r\n")==token.npos &&
                token.find('\0')==token.npos,column);
        if (!row.empty()) row += '\t';
        row += token;
    }
    return row + '\n';
}
} // namespace

Installation read_package(const std::filesystem::path& directory) {
    const auto bytes = read_file(directory/"set.json", 4*1024*1024);
    std::vector<std::set<std::string>> keys;
    auto uniqueKeys = [&](int,Json::parse_event_t event,Json& item) {
        using Event=Json::parse_event_t;
        if (event==Event::object_start) keys.emplace_back();
        if (event==Event::key) require(keys.back().insert(item.get<std::string>()).second,"duplicate key");
        if (event==Event::object_end) keys.pop_back();
        return true;
    };
    const auto doc = Json::parse(bytes,uniqueKeys);
    const bool compiled=doc.at("schema")=="reht2.set/3";
    require(compiled || doc.at("schema")=="reht2.set/2","schema");
    require(doc.at("api").is_number_unsigned() && doc.at("api")==assets::resource_api,"incompatible_api");
    std::map<std::string,std::string> fields, records;
    fields["engine"]=std::to_string(assets::resource_api);
    for (const auto key : {"id","version","provider"}) fields[key]=doc.at(key).get<std::string>();
    const bool layer = fields.at("provider")=="overlay";
    if (layer) fields["base"]=doc.at("base").get<std::string>();
    const bool native = layer || fields.at("provider")=="native";
    if (native) {
        const auto& categories = doc.at("categories");
        require(categories.is_object() && !doc.contains("objects"), "categories");
        for (const auto& pair : categories.items()) {
            const auto& kind=pair.key();
            const auto& value=pair.value();
            require(!fields.count(kind),"reserved field");
            if (value.is_string()) fields[kind]=value.get<std::string>();
            else {
                records[kind]=record(kind,value);
                fields[kind]="inline/"+kind;
            }
        }
    }
    Installation result{directory,assets::manifest_fields(std::move(fields)),{}};
    result.manifest.records=std::move(records);
    if (native) return result;

    const auto& table=doc.at("objects");
    require(!doc.contains("categories") && table.is_object() && !table.empty() && table.size()<=4096,"objects");
    std::uint64_t total=0;
    for (const auto& pair : table.items()) {
        const auto& alias=pair.key();
        const auto& value=pair.value();
        require(!alias.empty() && alias.size()<=160 && alias.front()!='/' && alias.back()!='/' &&
                alias.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-./")==alias.npos &&
                alias.find("..")==alias.npos && alias.find("//")==alias.npos,alias);
        Object obj{value.at("sha256").get<std::string>(),value.at("category").get<std::string>(),
                   value.value("text",std::string{}),value.at("size").get<std::uint64_t>()};
        require(obj.digest.size()==64 && obj.digest.find_first_not_of("0123456789abcdef")==obj.digest.npos,alias);
        require(obj.size>0 && obj.size<=256*1024*1024 && (total+=obj.size)<=2147483648ULL,alias);
        obj.codec=value.value("codec",std::string{});
        std::string expected;
        if (alias=="vehicle.tech") {
            expected="reht2.vehicles/1";
            require(obj.category=="vehicles" && obj.size<=2*1024*1024,alias);
            obj.vehicles=true;
        } else if (compiled) {
            const auto ext=std::filesystem::path(alias).extension();
            if (ext==".way") expected="reht2.roads/1";
            if (ext==".b3d") expected="reht2.scene/1";
            if (ext==".res") expected="reht2.library/1";
            if (ext==".sch" || ext==".cnf") expected="reht2.table/1";
        }
        require(obj.codec==expected,"codec "+alias);
        if (value.contains("text")) {
            require((alias=="truck.ini" || alias=="kmjin.ini") && obj.category=="settings" &&
                    !obj.text.empty() && obj.size<=128*1024,alias);
        }
        result.objects.emplace(alias,std::move(obj));
    }
    return result;
}
} // namespace reht2::adapters
