#pragma once

#include "core/config/Value.h"
#include "third_party/nlohmann/json.hpp"
#include <limits>

// Shared settings codec. The game has its VFS, the launcher reads only the profile.
namespace config {
using Json = nlohmann::ordered_json;

inline Value FromJson(const Json& json) {
    switch (json.type()) {
        case Json::value_t::boolean:
            return Value(json.get<bool>());
        case Json::value_t::number_integer:
            return Value(json.get<int64>());
        case Json::value_t::number_unsigned: {
            const uint64 number = json.get<uint64>();
            if (number > static_cast<uint64>(std::numeric_limits<int64>::max())) {
                return Value(static_cast<double>(number));
            }
            return Value(static_cast<int64>(number));
        }
        case Json::value_t::number_float:
            return Value(json.get<double>());
        case Json::value_t::string:
            return Value(json.get<std::string>());
        case Json::value_t::array: {
            Value value = Value::MakeArray();
            for (const Json& item : json) {
                value.Push(FromJson(item));
            }
            return value;
        }
        case Json::value_t::object: {
            Value value = Value::MakeObject();
            for (auto it = json.begin(); it != json.end(); ++it) {
                value.Slot(it.key()) = FromJson(it.value());
            }
            return value;
        }
        default:
            return Value();
    }
}

inline Json ToJson(const Value& value) {
    switch (value.GetType()) {
        case Value::Type::Bool:
            return Json(value.AsBool());
        case Value::Type::Integer:
            return Json(value.AsInteger());
        case Value::Type::Real:
            return Json(value.AsReal());
        case Value::Type::String:
            return Json(value.AsString());
        case Value::Type::Array: {
            Json json = Json::array();
            for (size_t i = 0; i < value.Size(); ++i) {
                json.push_back(ToJson(value.At(i)));
            }
            return json;
        }
        case Value::Type::Object: {
            Json json = Json::object();
            for (const Value::Member& member : value.Members()) {
                json[member.mKey] = ToJson(member.mValue);
            }
            return json;
        }
        default:
            return Json();
    }
}
} // namespace config
