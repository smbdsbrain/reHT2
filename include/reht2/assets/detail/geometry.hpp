#pragma once
#include <reht2/assets/scene.hpp>

namespace reht2::assets::geometry {
struct Transform {
    std::array<double, 12> axes{1,0,0, 0,1,0, 0,0,1, 0,0,0};

    Transform compose(const std::array<float, 12>& basis) const {
        Transform result;
        for (std::size_t i = 0; i < 12; ++i) {
            const auto row = i % 3, column = i - row;
            double v = i >= 9 ? axes[i] : 0;
            for (std::size_t k = 0; k < 3; ++k) v += axes[3 * k + row] * basis[column + k];
            result.axes[i] = v;
        }
        return result;
    }

    model::Vertex apply(const formats::Corner& source, const model::Vec3& origin) const {
        model::Vertex out{{}, source.uv};
        for (std::size_t i = 0; i < 3; ++i) {
            double v = axes[i + 9] - origin[i];
            for (std::size_t k = 0; k < 3; ++k) v += axes[3 * k + i] * source.position[k];
            if (!(v >= -1e7 && v <= 1e7)) throw base::Diagnostic{"mesh", 0, "transform", "invalid_position"};
            out.position[i] = static_cast<float>(v);
        }
        return out;
    }
};

} // namespace reht2::assets::geometry
