#pragma once

#include <reht2/assets/catalog.hpp>
#include <reht2/formats/variants.hpp>
#include <reht2/model/variant.hpp>

namespace reht2::assets {
using Variants=std::vector<model::Variant>;
[[nodiscard]] base::Result<Variants> load_variants(const std::string& path,base::ByteView bytes,
                                                  const Catalog& catalog);
} // namespace reht2::assets
