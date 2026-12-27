#pragma once

#include <reht2/ports/store.hpp>

namespace reht2::assets {

// API version of the decoded resources, independent of the application version.
inline constexpr unsigned resource_api=1;
enum class Provider { native, steam, gog, cd, overlay, compiled };
struct Manifest {
    std::string id,version,base;
    Provider provider{};
    std::map<std::string,std::string> files;
    std::map<std::string,std::string> records;
    std::string key() const { return id+"@"+version; }
};

struct ResourceSet {
    Manifest manifest;
    std::vector<std::string> overlays;
    std::map<std::string,std::string> contents;
    std::uint64_t fingerprint=0;
    bool independent() const { return manifest.provider==Provider::native; }
};

[[nodiscard]] Manifest parse_manifest(std::string_view text);
[[nodiscard]] Manifest manifest_fields(std::map<std::string,std::string> fields);
struct Layer {
    const Manifest& manifest;
    const ports::IReadStore& store;
};
[[nodiscard]] ResourceSet resolve(Layer base,const std::vector<Layer>& overlays);

} // namespace reht2::assets
