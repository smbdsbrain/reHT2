#pragma once
#include <map>
#include <string>

namespace reht2::model {
struct RoadAccess {
    unsigned marker=0;
    bool tunnel=false;
};
using AccessMap=std::map<std::string,RoadAccess>;
} // namespace reht2::model
