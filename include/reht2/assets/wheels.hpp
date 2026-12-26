#pragma once
#include <reht2/assets/catalog.hpp>
#include <reht2/model/wheels.hpp>

namespace reht2::assets {
base::Result<std::vector<model::WheelRig>> wheel_rigs(const ports::IReadStore&,const Catalog&);
base::Result<model::Grip> grip_table(const std::string&,base::ByteView);
} // namespace reht2::assets
