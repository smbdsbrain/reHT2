#include <reht2/adapters/directory.hpp>

#include <algorithm>
#include <fstream>
#include <limits>
#include <utility>

namespace reht2::adapters {
namespace {
namespace fs = std::filesystem;

class FileSource final : public ports::IByteSource {
public:
    explicit FileSource(const fs::path& path) : file_(path, std::ios::binary | std::ios::ate) {
        const auto end = file_.tellg();
        if (end >= 0) {
            size_ = static_cast<std::uint64_t>(end);
            valid_ = true;
        }
    }

    bool valid() const noexcept { return valid_; }
    std::uint64_t size() const noexcept override { return size_; }

    ports::Transfer read_at(std::uint64_t offset, std::uint8_t* dst,
                            std::size_t length) const noexcept override {
        using ports::IoError;
        if (offset > size_ || length > size_ - offset || (!dst && length) ||
            length > static_cast<std::uint64_t>(std::numeric_limits<std::streamsize>::max())) {
            return {0, IoError::invalid_range};
        }
        if (!length) return {0, IoError::none};
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset));
        file_.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(length));
        const auto count = static_cast<std::size_t>(file_.gcount());
        return {count, count == length ? IoError::none : IoError::short_read};
    }

private:
    mutable std::ifstream file_;
    std::uint64_t size_ = 0;
    bool valid_ = false;
};

class Directory final : public ports::IReadStore {
public:
    Directory(fs::path root, ports::ResourceIndex index)
        : root_(std::move(root)), index_(std::move(index)) {}

    const ports::ResourceIndex& index() const noexcept override { return index_; }

    std::unique_ptr<ports::IByteSource> open(std::string_view relative) const override {
        const auto* name = index_.find(relative);
        if (!name) return nullptr;

        // Never concatenate the caller's spelling. Recheck after indexing, including parents.
        const auto path = root_ / fs::u8path(*name);
        std::error_code ec;
        if (fs::canonical(path, ec) != path || ec || !fs::is_regular_file(path, ec)) return nullptr;
        auto file = std::make_unique<FileSource>(path);
        if (!file->valid()) return nullptr;
        return file;
    }

private:
    fs::path root_;
    ports::ResourceIndex index_;
};

} // namespace

base::Result<std::unique_ptr<ports::IReadStore>> open_directory(const fs::path& root) {
    std::error_code ec;
    const auto base_dir = fs::canonical(root, ec);
    if (ec || !fs::is_directory(base_dir, ec)) return base::Diagnostic{".", 0, "root", "not_directory"};

    std::vector<std::string> paths;
    fs::recursive_directory_iterator it(base_dir, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const auto& path = it->path();
        const auto name = path.lexically_relative(base_dir).generic_u8string();
        if (it.depth() >= 64 || paths.size() >= 100000) {
            return base::Diagnostic{name, 0, "index", "limit_exceeded"};
        }
        const auto status = it->symlink_status(ec);
        if (ec) break;
        if (fs::is_symlink(status) || (fs::is_directory(status) && fs::canonical(path, ec) != path)) {
            return base::Diagnostic{name, 0, "path", "link_forbidden"};
        }
        if (ec) break;
        if (name.find('\\') != std::string::npos) {
            return base::Diagnostic{name, 0, "path", "invalid_path"};
        }
        if (fs::is_regular_file(status)) paths.push_back(name);
    }
    if (ec) return base::Diagnostic{".", 0, "index", "io_error"};
    std::sort(paths.begin(), paths.end());
    auto index = ports::ResourceIndex::build(paths);
    if (auto* error = std::get_if<base::Diagnostic>(&index)) return *error;
    return std::make_unique<Directory>(base_dir, std::get<ports::ResourceIndex>(std::move(index)));
}

} // namespace reht2::adapters
