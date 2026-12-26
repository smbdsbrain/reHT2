#pragma once

#include <reht2/assets/variants.hpp>
#include <reht2/formats/dealers.hpp>
#include <reht2/model/dealer.hpp>

namespace reht2::assets {
[[nodiscard]] base::Result<model::DealerCatalog> load_dealers(
    const std::string& path,base::ByteView bytes,const Variants& variants);
} // namespace reht2::assets
