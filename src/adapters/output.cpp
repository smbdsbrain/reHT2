#include <reht2/adapters/output.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace reht2::adapters {
namespace fs = std::filesystem;

std::vector<std::uint8_t> read_file(const fs::path& path, std::size_t limit) {
    if (!fs::is_regular_file(fs::symlink_status(path))) throw std::runtime_error("not_a_regular_file");
    const auto size = fs::file_size(path);
    if (!size || size>limit) throw std::runtime_error("invalid_file_size");
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
    std::ifstream input(path,std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(bytes.data()),static_cast<std::streamsize>(size)) ||
        input.peek()!=std::char_traits<char>::eof()) throw std::runtime_error("read_failed");
    return bytes;
}

void publish(const fs::path& data, const fs::path& output, base::ByteView bytes, CanReplace replace,
             std::size_t replace_limit) {
    if (!bytes.data || !bytes.size || !output.has_filename() || output.filename()=="." ||
        output.filename()==".." || output.filename().u8string().find(':')!=std::string::npos)
        throw std::runtime_error("invalid_output");
    const auto parent = fs::canonical(fs::absolute(output).parent_path());
    for (auto p=parent;;p=p.parent_path()) {
        if (fs::equivalent(p,data) || fs::exists(p/"set.tsv") || fs::exists(p/"set.json") ||
            (fs::exists(p/"vehicle.tech") && fs::is_directory(p/"ENV")))
            throw std::runtime_error("output_inside_installation");
        if (p==p.root_path()) break;
    }
    const auto path = parent/output.filename();
    auto staging = path;
    staging += ".writing";
    if (!fs::create_directory(staging)) throw std::runtime_error("writer_busy");
    const auto tmp = staging/"payload";
    try {
        std::ofstream file(tmp,std::ios::binary);
        file.write(reinterpret_cast<const char*>(bytes.data),static_cast<std::streamsize>(bytes.size));
        file.close();
        if (!file) throw std::runtime_error("write_failed");
        const auto check = read_file(tmp,bytes.size);
        if (check.size()!=bytes.size || !std::equal(check.begin(),check.end(),bytes.data))
            throw std::runtime_error("write_verification_failed");
        const auto status = fs::symlink_status(path);
        if (fs::exists(status)) {
            if (!replace || !fs::is_regular_file(status) || fs::hard_link_count(path)!=1)
                throw std::runtime_error("output_exists");
            const auto prior = read_file(path,replace_limit);
            if (!replace({prior.data(),prior.size()})) throw std::runtime_error("foreign_output");
        }
        // The staging directory and target share a parent and volume. Never
        // remove an old checkpoint to work around a failed rename.
        fs::rename(tmp,path);
    } catch (...) {
        std::error_code ec;
        fs::remove(tmp,ec);
        fs::remove(staging,ec);
        throw;
    }
    std::error_code ec;
    fs::remove(staging,ec);
}
} // namespace reht2::adapters
