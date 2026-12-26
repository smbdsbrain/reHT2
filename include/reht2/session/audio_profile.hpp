#pragma once

#include <reht2/base/reader.hpp>
#include <reht2/model/road_sound.hpp>
#include <optional>

namespace reht2::session {
struct AudioProfile {
    static constexpr unsigned file_size=52;
    static std::vector<std::uint8_t> save(const model::AudioState&);
    static std::optional<model::AudioState> load(base::ByteView) noexcept;
    static bool valid_file(base::ByteView bytes) noexcept { return bool(load(bytes)); }
};
} // namespace reht2::session
