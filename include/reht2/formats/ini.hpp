#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <map>

namespace reht2::formats {
constexpr std::size_t ini_limit=128*1024;
struct IniValue {
    std::string text;
    std::size_t offset;
};
using Section=std::map<std::string,IniValue>;
using Ini=std::map<std::string,Section>;
base::Result<Ini> parse_ini(const std::string& path,base::ByteView);
} // namespace reht2::formats
