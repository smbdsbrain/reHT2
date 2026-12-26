#include <reht2/assets/atlas.hpp>
#include <reht2/assets/detail/geometry.hpp>
#include <reht2/assets/fingerprint.hpp>

#include <algorithm>
#include <charconv>
#include <numeric>
#include <utility>

namespace reht2::assets {
namespace {

using model::Vertex;
using formats::B3dNode;

template<class T>
T checked(base::Result<T> result) {
    if (auto* error = std::get_if<base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

ports::ByteBuffer read(const ports::IReadStore& source, const std::string& path) {
    auto file = source.open(path);
    if (!file) throw base::Diagnostic{path, 0, "file", "missing"};
    ports::ByteBuffer data;
    if (ports::read_all(*file, 4 * 1024 * 1024, data) != ports::IoError::none)
        throw base::Diagnostic{path, 0, "file", "read_error_or_limit"};
    return data;
}

std::string_view next(std::string_view& line) {
    const auto start = line.find_first_not_of(" \t");
    if (start == line.npos) return {};
    line.remove_prefix(start);
    const auto n = line.find_first_of(" \t");
    const auto result = line.substr(0, n);
    line.remove_prefix(result.size());
    return result;
}

std::size_t storage(const std::vector<B3dNode>& nodes) {
    std::size_t bytes = nodes.capacity() * sizeof(B3dNode);
    for (const auto& n : nodes) {
        bytes += n.name.capacity() + n.references[0].capacity() + n.references[1].capacity() + 3;
        bytes += n.triangles.capacity() * sizeof(formats::Triangle) + storage(n.children);
    }
    return bytes;
}

using geometry::Transform;

model::Material decode(std::size_t slot,const std::string& res_,const formats::B3d& map_,
                       const formats::Res& archive_,base::ByteView data_,std::size_t& texels_left_,
                       std::vector<std::uint64_t>* keys) {
    if (slot>=map_.materials.size()) throw base::Diagnostic{res_,slot,"slot","out_of_range"};
    if (slot >= archive_.materials.size()) throw base::Diagnostic{res_, 0, "material", "missing"};
    const auto& text = archive_.materials[slot];
    std::string_view tokens(text);
    model::Material mat;
    mat.slot = static_cast<std::uint32_t>(slot);
    mat.name = std::string(next(tokens));
    if (mat.name != map_.materials[slot]) throw base::Diagnostic{res_, 0, "material", "name_mismatch"};
    const auto type = next(tokens);
    const auto id = next(tokens);
    std::uint32_t index = 0;
    if (id.empty()) throw base::Diagnostic{res_, 0, "reference", "missing"};
    const auto result = std::from_chars(id.data(), id.data() + id.size(), index);
    if (!index || result.ec != std::errc{} || result.ptr != id.data() + id.size())
        throw base::Diagnostic{res_, 0, "reference", "invalid_index"};
    --index; // RES references are one-based, B3D slots are zero-based.
    if (type == "col") {
        if (index >= archive_.colors.size()) throw base::Diagnostic{res_, 0, "color", "out_of_range"};
        const auto c = archive_.colors[index];
        mat.rgba = {c, c, c, 255};
    } else {
        if (type != "tex" && type != "ttx") throw base::Diagnostic{res_, 0, "material", "unsupported"};
        if (index >= archive_.textures.size()) throw base::Diagnostic{res_, 0, "texture", "out_of_range"};
        const auto& file = archive_.textures[index];
        auto image = checked(formats::parse_texture(res_, data_, file, type == "ttx"));
        if (image.rgba.size() > texels_left_) throw base::Diagnostic{res_, file.offset, "texture", "budget"};
        texels_left_ -= image.rgba.size();
        mat.width = image.width;
        mat.height = image.height;
        mat.rgba = std::move(image.rgba);
        mat.repeat = text.find("notile") == text.npos;
        if (type == "ttx") mat.pass = model::Pass::cutout;
        for (std::size_t i = 3; i < mat.rgba.size(); i += 4) {
            if (mat.rgba[i] && mat.rgba[i] != 255) mat.pass = model::Pass::transparent;
            else if (mat.rgba[i] == 0 && mat.pass == model::Pass::opaque) mat.pass = model::Pass::cutout;
        }
    }
    if (!keys) return mat;
    Fingerprint key;
    key.field("material-1");
    key.field(text);
    key.word(mat.width);
    key.word(mat.height);
    for (auto byte : mat.rgba) key.byte(byte);
    keys->push_back(key.value());
    return mat;
}

class Assembler {
public:
    Assembler(const std::string& b3d, const std::string& res, const formats::B3d& map,
              const formats::Res& archive, base::ByteView data)
        : b3d_(b3d), res_(res), map_(map), archive_(archive), data_(data), groups_(map.materials.size()) {}

    Section build(model::Vec3 origin, const std::vector<std::string>& rooms) {
        output_.scene.origin = origin;
        output_.nodes = map_.counts;
        Fingerprint res_hash;
        res_hash.field("res-1");
        res_hash.field(res_);
        for (std::size_t i = 0; i < data_.size; ++i) res_hash.byte(data_.data[i]);
        output_.archive_key = res_hash.value();

        for (const auto& n : map_.roots) {
            if (n.kind == 4 || n.kind == 24) {
                if (!defs_.emplace(n.name, &n).second)
                    throw base::Diagnostic{b3d_, n.offset, "definition", "duplicate"};
            }
        }
        std::size_t loaded = 0;
        for (const auto& n : map_.roots) {
            if (n.kind != 19) continue;
            if (!rooms.empty() && std::find(rooms.begin(), rooms.end(), n.name) == rooms.end()) continue;
            visit(n, {}, 0);
            ++loaded;
        }
        if (!rooms.empty() && loaded != rooms.size())
            throw base::Diagnostic{b3d_, 0, "room", "missing_or_duplicate"};

        std::size_t largest = 0;
        Fingerprint hash;
        hash.field("static-1");
        for (float v : origin) hash.real(v);
        for (std::size_t i = 0; i < groups_.size(); ++i) {
            const auto& group = groups_[i];
            if (group.empty()) continue;
            largest = std::max(largest, group.size());
            const auto material = static_cast<std::uint32_t>(output_.scene.materials.size());
            output_.scene.materials.push_back(decode(i,res_,map_,archive_,data_,texels_left_,&output_.material_keys));
            std::vector<std::uint32_t> indices(group.size());
            std::iota(indices.begin(), indices.end(), 0u);
            auto meshes = checked(split_mesh(group, indices, material));
            for (auto& mesh : meshes) {
                hash.word(i);
                hash.word(mesh.vertices.size());
                hash.word(mesh.indices.size());
                for (const auto& vertex : mesh.vertices) {
                    for (float x : vertex.position) hash.real(x);
                    for (float x : vertex.uv) hash.real(x);
                }
                for (auto index : mesh.indices) hash.word(index);
                output_.scene.meshes.push_back(std::move(mesh));
            }
        }
        if (output_.scene.meshes.empty()) throw base::Diagnostic{b3d_, 0, "geometry", "empty"};
        output_.geometry_key = hash.value();

        // Conservative simultaneous capacities for decoded data and import workspace.
        auto& bytes = output_.temporary_bytes;
        bytes = storage(map_.roots) + map_.scratch_bytes + groups_.capacity() * sizeof(groups_[0]);
        for (const auto& g : groups_) bytes += g.capacity() * sizeof(Vertex);
        for (const auto& label : map_.materials) bytes += sizeof(label) + label.capacity() + 1;
        for (const auto& line : archive_.materials) bytes += sizeof(line) + line.capacity() + 1;
        for (const auto& file : archive_.textures) bytes += sizeof(file) + file.label.capacity() + 1;
        bytes += archive_.colors.capacity() + 2 * largest * sizeof(std::uint32_t);
        return std::move(output_);
    }

private:
    void visit(const B3dNode& n, const Transform& world, unsigned links) {
        if (!visits_left_ || links > 12) throw base::Diagnostic{b3d_, n.offset, "instance", "limit_or_cycle"};
        --visits_left_;
        if (n.kind == 18) {
            const auto& name = n.references[1];
            const auto space = defs_.find(n.references[0]);
            const auto group = defs_.find(name);
            if (group == defs_.end() && name == "AnmObj0001") {
                ++output_.external[name];
                return;
            }
            if (space == defs_.end() || space->second->kind != 24 ||
                group == defs_.end() || group->second->kind != 4)
                throw base::Diagnostic{b3d_, n.offset, "instance", "missing_space_or_group"};
            ++output_.instances;
            visit(*group->second, world.compose(space->second->space), links + 1);
            return;
        }
        const auto local = n.kind == 24 ? world.compose(n.space) : world;
        for (const auto& t : n.triangles) {
            if (!triangles_left_) throw base::Diagnostic{b3d_, n.offset, "triangles", "limit_exceeded"};
            --triangles_left_;
            for (const auto& vertex : t.corners)
                groups_[t.material].push_back(local.apply(vertex, output_.scene.origin));
        }
        for (const auto& child : n.children) visit(child, local, links);
    }

    const std::string& b3d_;
    const std::string& res_;
    const formats::B3d& map_;
    const formats::Res& archive_;
    base::ByteView data_;
    std::vector<std::vector<Vertex>> groups_;
    std::map<std::string, const B3dNode*> defs_;
    Section output_;
    std::size_t visits_left_ = 100000, triangles_left_ = 125000, texels_left_ = 24 * 1024 * 1024;
};

} // namespace

base::Result<unsigned> paint_slot(const formats::Res& res,unsigned slot,unsigned paint) {
    if (paint>5 || slot>=res.materials.size()) return base::Diagnostic{"res",slot,"paint","range"};
    unsigned visited[5]{};
    for (unsigned step=0;step<paint;++step) {
        visited[step]=slot;
        std::string_view line=res.materials[slot];
        next(line); // skip the name even if it is literally "par"
        unsigned link=0;
        for (auto tag=next(line);!tag.empty();tag=next(line)) {
            if (tag!="par") continue;
            const auto arg=next(line);
            if (link || arg.empty()) return base::Diagnostic{"res",slot,"par","invalid_link"};
            const auto parsed=std::from_chars(arg.data(),arg.data()+arg.size(),link);
            if (parsed.ec!=std::errc{} || parsed.ptr!=arg.data()+arg.size() || !link || link>res.materials.size())
                return base::Diagnostic{"res",slot,"par","invalid_link"};
        }
        if (!link) break;
        slot=link-1;
        for (unsigned i=0;i<=step;++i) if (visited[i]==slot)
            return base::Diagnostic{"res",slot,"par","cycle"};
    }
    return slot;
}

base::Result<model::Material> material_at(const Source& src,std::size_t slot) {
    auto& p=src.package;
    std::size_t budget=16*1024*1024;
    try {
        return decode(slot,p.path,src.library.model,p.res,{p.bytes.data(),p.bytes.size()},budget,nullptr);
    } catch (const base::Diagnostic& error) { return error; }
}

base::Result<HeaderList> scan_headers(const ports::IReadStore& store) {
    HeaderList result;
    try {
        for (const auto& item : store.index().names()) {
            const std::string_view p = item.first;
            if (p.size() <= 8 || p.substr(0, 4) != "env/" || p.find('/', 4) != p.npos ||
                p.substr(p.size() - 4) != ".b3d") continue;
            auto data = read(store, item.first);
            result.emplace(item.first, checked(formats::b3d_header(item.first, {data.data(), data.size()})));
        }
        if (result.empty()) return base::Diagnostic{"env/*.b3d", 0, "maps", "missing"};
        return result;
    } catch (const base::Diagnostic& error) { return error; }
}

base::Result<Section> load_section(const ports::IReadStore& store, const std::string& code, model::Vec3 origin,
                                   const std::vector<std::string>& rooms) {
    if (code.size() != 2 || code.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != code.npos)
        return base::Diagnostic{".", 0, "map", "invalid_name"};
    const auto b3d = "env/" + code + ".b3d";
    const auto res = "env/" + code + ".res";
    try {
        const auto model_data = read(store, b3d);
        const auto map = checked(formats::parse_b3d(b3d, {model_data.data(), model_data.size()}));
        const auto data = read(store, res);
        const base::ByteView bytes{data.data(), data.size()};
        const auto archive = checked(formats::parse_res(res, bytes));
        auto section = Assembler(b3d, res, map, archive, bytes).build(origin, rooms);
        section.input_bytes = model_data.size() + data.size();
        section.temporary_bytes += model_data.capacity() + data.capacity();
        return section;
    } catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::assets
