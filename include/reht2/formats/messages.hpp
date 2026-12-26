#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <map>

namespace reht2::formats {
using Messages=std::map<std::string,std::string>;
inline constexpr std::size_t messages_limit=256*1024;
base::Result<Messages> parse_messages(const std::string&,base::ByteView);
}
