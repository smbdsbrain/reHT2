#pragma once
#include <reht2/formats/font.hpp>
#include <reht2/model/font.hpp>
#include <utility>

namespace reht2::assets {
inline std::optional<model::BitmapFont> font(base::ByteView bytes,bool cyrillic) {
    auto table=formats::font(bytes);
    if (!table) return {};
    return model::BitmapFont{table->width,table->height,table->start,table->advance,
                             std::move(table->ink),cyrillic};
}
} // namespace reht2::assets
