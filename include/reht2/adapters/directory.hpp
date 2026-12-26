#pragma once

#include <reht2/ports/store.hpp>

#include <filesystem>

namespace reht2::adapters {

// Index a stable directory without following links. No write operation is exposed.
[[nodiscard]] base::Result<std::unique_ptr<ports::IReadStore>>
open_directory(const std::filesystem::path& root);

} // namespace reht2::adapters
