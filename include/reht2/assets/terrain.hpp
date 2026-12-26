#pragma once
#include <reht2/assets/catalog.hpp>
#include <reht2/model/terrain.hpp>
#include <reht2/model/scene.hpp>
#include <memory>

namespace reht2::assets {
using TerrainPtr=std::shared_ptr<const model::Terrain>;
base::Result<TerrainPtr> terrain(const std::array<base::ByteView,3>&);
base::Result<TerrainPtr> terrain(const ports::IReadStore&);
unsigned append_terrain(model::Scene&,const model::Terrain&,const formats::Room&,std::optional<double> water);
} // namespace reht2::assets
