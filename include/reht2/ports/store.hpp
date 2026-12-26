#pragma once

#include <reht2/base/result.hpp>
#include <reht2/ports/source.hpp>

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace reht2::ports {

// Keys use '/' and ASCII case folding. Values preserve the spelling on disk.
class ResourceIndex {
public:
    using Names = std::map<std::string, std::string>;
    [[nodiscard]] static base::Result<ResourceIndex> build(const std::vector<std::string>& paths);
    [[nodiscard]] const Names& names() const noexcept { return names_; }
    [[nodiscard]] const std::string* find(std::string_view relative) const;

private:
    Names names_;
};

class IReadStore {
public:
    virtual ~IReadStore() = default;
    [[nodiscard]] virtual const ResourceIndex& index() const noexcept = 0;
    [[nodiscard]] virtual std::unique_ptr<IByteSource> open(std::string_view relative) const = 0;
};

} // namespace reht2::ports
