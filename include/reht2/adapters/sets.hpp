#pragma once

#include <reht2/assets/resource_set.hpp>
#include <filesystem>

namespace reht2::adapters {
struct Object {
    std::string digest, category, text;
    std::uint64_t size;
    bool vehicles = false;
    std::string codec{};
    std::string path() const {
        return "objects/"+digest+(codec.empty() ? ".bin" : (codec=="reht2.library/1" || codec=="reht2.scene/1") ? ".rpk" : ".json");
    }
};
struct Installation {
    std::filesystem::path root;
    assets::Manifest manifest;
    std::map<std::string,Object> objects;
};
[[nodiscard]] Installation read_package(const std::filesystem::path& directory);
struct Registry {
    std::map<std::string,Installation> installed;
    std::vector<std::string> problems;
    const Installation& find(const std::string& id) const;
};
[[nodiscard]] Registry discover(const std::vector<std::filesystem::path>& roots);

struct Selection {
    std::string id;
    std::vector<std::string> overlays;
};
struct Mounted {
    std::filesystem::path root;
    std::unique_ptr<ports::IReadStore> store;
    assets::ResourceSet resources;
};
[[nodiscard]] Mounted mount(const Registry&,const Selection&);
[[nodiscard]] Selection read_selection(const std::filesystem::path&);
void write_selection(const Registry&,const Selection&,const std::filesystem::path&);
} // namespace reht2::adapters
