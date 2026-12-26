#pragma once
#include <reht2/model/sport.hpp>
#include <reht2/ports/store.hpp>

namespace reht2::assets {
[[nodiscard]] base::Result<model::Arena> arena(const ports::IReadStore&,model::Sport,unsigned direction=1);
} // namespace reht2::assets
