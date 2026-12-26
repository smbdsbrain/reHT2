#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/base/result.hpp>
#include <array>
#include <map>
#include <vector>

namespace reht2::formats {
struct Chassis {
    std::string prefix,cabin;
    std::array<float,3> centre;
    std::array<float,3> saddle,pin,heat;
    float pin_shift;
    std::array<float,2> width;
    std::array<float,8> travel;
    std::array<bool,8> driven,steered,braked;
};
using Mounts=std::map<std::string,std::array<float,3>>;
using Coefficients=std::array<std::array<float,14>,8>;
inline constexpr std::size_t grip_size=8+8*14*4;
base::Result<Mounts> wheel_frames(const std::string&,base::ByteView);
base::Result<std::vector<Chassis>> chassis(const std::string&,base::ByteView);
base::Result<Coefficients> coefficients(const std::string&,base::ByteView);
} // namespace reht2::formats
