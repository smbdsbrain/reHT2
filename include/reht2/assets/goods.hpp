#pragma once

#include <reht2/formats/goods.hpp>
#include <reht2/model/freight.hpp>

namespace reht2::assets {
[[nodiscard]] base::Result<std::vector<model::Product>> load_goods(
    const std::string& path, base::ByteView bytes);
} // namespace reht2::assets
