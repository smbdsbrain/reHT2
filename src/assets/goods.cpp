#include <reht2/assets/goods.hpp>

#include <utility>

namespace reht2::assets {
base::Result<std::vector<model::Product>> load_goods(const std::string& path, base::ByteView bytes) {
    auto parsed = formats::parse_goods(path,bytes);
    if (auto* error = std::get_if<base::Diagnostic>(&parsed)) return *error;
    std::vector<model::Product> products;
    for (auto& row : std::get<std::vector<formats::GoodsRow>>(parsed)) {
        const auto id = static_cast<std::uint32_t>(products.size());
        products.push_back({std::move(row.key), id, row.trucks ? model::Body::truck : model::Body::car,
                            row.mass, row.volume, row.value, row.pricing, row.resistance,
                            row.fuel, row.illegal, row.mafia,{},0,row.illicit_factor});
    }
    return products;
}
} // namespace reht2::assets
