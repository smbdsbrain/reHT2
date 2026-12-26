#pragma once

#include <reht2/adapters/sets.hpp>
#include <optional>

namespace trip {
// Cancellation must leave the settings and the previous journal untouched.
std::optional<reht2::adapters::Selection> choose_set(const reht2::adapters::Registry&, bool headless);
}
