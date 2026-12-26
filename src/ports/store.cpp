#include <reht2/ports/store.hpp>

#include <utility>

namespace reht2::ports {
namespace {

std::string normalize(std::string_view path) {
    std::string key(path);
    for (char& ch : key) {
        if (ch == '\\') ch = '/';
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        if (ch == ':' || static_cast<unsigned char>(ch) < 32) return {};
    }
    const std::string_view view(key);
    std::size_t start = 0;
    for (;;) {
        const auto end = view.find('/', start);
        const auto part = view.substr(start, end - start);
        if (part.empty() || part.back() == '.' || part.back() == ' ') return {};
        if (end == view.npos) break;
        start = end + 1;
    }
    return key;
}

} // namespace

base::Result<ResourceIndex> ResourceIndex::build(const std::vector<std::string>& paths) {
    ResourceIndex result;
    for (const auto& path : paths) {
        auto key = normalize(path);
        if (key.empty()) return base::Diagnostic{path, 0, "path", "invalid_path"};
        const auto [it, ok] = result.names_.emplace(std::move(key), path);
        if (!ok) return base::Diagnostic{path, 0, "path", "ambiguous_path", it->second};
    }
    return result;
}

const std::string* ResourceIndex::find(std::string_view relative) const {
    const auto it = names_.find(normalize(relative));
    return it == names_.end() ? nullptr : &it->second;
}

} // namespace reht2::ports
