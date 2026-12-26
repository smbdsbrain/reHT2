#pragma once

#include <cstddef>
#include <string>
#include <variant>

namespace reht2::base {

struct Diagnostic {
    std::string path;
    std::size_t offset; // Absolute byte offset in path. Zero for resource-level errors.
    std::string field;
    std::string reason;
    std::string other_path{};
};

// No partially decoded value exists on the error branch.
template<class T>
using Result = std::variant<T, Diagnostic>;

} // namespace reht2::base
