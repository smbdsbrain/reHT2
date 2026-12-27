#include "bundle.hpp"
#include "game/blocks/BlockSource.h"
#include "game/blocks/BlockBase.h"
#include "io/FilePath.h"
#include "io/GameFile.h"
#include <algorithm>

using reht2::game::require_asset;

namespace {
std::vector<std::string> strings(const reht2::game::Json& list) {
    require_asset(list.is_array() && list.size() <= 1000000, "scene ids");
    std::vector<std::string> out;
    out.reserve(list.size());
    for (const auto& item : list) {
        auto key = FilePath::Utf8ToGame(item.get<std::string>());
        require_asset(key.size() < 32 && key.find('\0') == key.npos, "scene id");
        out.push_back(std::move(key));
    }
    return out;
}

FileBlockType factory(const std::string& kind) {
    using T = FileBlockType;
    static const std::pair<const char*, T> types[] = {
        {"placeholder",T::Base}, {"camera",T::Base1}, {"partition",T::Container2},
        {"group",T::Container3}, {"instance",T::ContainerStatic}, {"attachment",T::Container5},
        {"mesh",T::Container6}, {"mesh_local",T::Container7}, {"faces",T::ModelElement},
        {"lod_plane",T::ContainerLod9}, {"lod_sphere",T::ContainerLod10}, {"lod_cylinder",T::ContainerLod11},
        {"plane",T::Block12}, {"point",T::Block13}, {"sphere",T::Block14},
        {"sphere_outside",T::Block15}, {"cylinder",T::Block16}, {"cylinder_outside",T::Block17},
        {"animation",T::AnmObj}, {"room",T::Room}, {"path",T::Block20}, {"switch",T::Ref},
        {"lod_angle",T::ContainerLod22}, {"hull",T::Block23}, {"space",T::Space},
        {"emitter",T::Sound25}, {"cull",T::CullGroup26}, {"sprite",T::Sprite},
        {"glow",T::Glow28}, {"fade",T::LodFade29}, {"portal",T::RoomDesc},
        {"sprite_lod",T::SpriteLod31}, {"light",T::ContainerLamp}, {"dots",T::GlowingDots},
        {"triangles",T::ModelElement35}, {"mesh_extended",T::Container36},
        {"mesh_local_extended",T::Container37}, {"environment",T::ContainerEnv},
        {"generator",T::BlockGenerator}, {"region",T::BlockRoom}
    };
    for (const auto& entry : types) if (kind == entry.first) return entry.second;
    throw std::invalid_argument("unknown scene node " + kind);
}
}

bool SceneInput::open(FILE* file) {
    reht2::game::Bundle data(file);
    if (!data.open("reht2.scene/1")) return false;
    const auto& doc = data.doc;
    materials = strings(doc.at("materials"));
    names = strings(doc.at("names"));
    for (const auto& id : doc.at("kinds")) kinds.push_back(static_cast<int>(factory(id.get<std::string>())));
    roots = doc.at("roots").get<int>();
    const auto& buffer = doc.at("nodes");
    const int size = data.length(buffer);
    require_asset(size % 4 == 0 && roots >= 0 && roots <= size / 24, "scene size");
    words.resize(size / 4);
    if (size) data.read(buffer, words.data(), size);
    return true;
}

SceneInput::Column SceneInput::slice(size_t n) {
    require_asset(n <= words.size() - cursor, "node length");
    cursor += n;
    return {cursor - n, cursor};
}

void SceneInput::lookup(uint32_t id, char* dest, size_t capacity) const {
    const auto& key = names.at(id);
    require_asset(key.size() < capacity, "node name");
    std::memcpy(dest, key.c_str(), key.size()+1);
}

int SceneInput::enter(char* name, size_t capacity) {
    require_asset(stack.size() < 256, "scene depth");
    const auto* h = words.data() + slice(6).pos;
    lookup(h[1], name, capacity);
    const int type = kinds.at(h[0]);
    require_asset(stack.empty() || type > 1, "invalid nested node");
    stack.push_back({slice(h[2]), slice(h[3]), slice(h[4]), slice(h[5])});
    return type;
}

void SceneInput::leave() {
    const auto& n = stack.back();
    require_asset(n.refs.pos == n.refs.end && n.ints.pos == n.ints.end &&
                  n.floats.pos == n.floats.end, "unread scene fields");
    stack.pop_back();
}

void SceneInput::finish() const {
    require_asset(stack.empty() && cursor == words.size(), "trailing scene nodes");
}

uint32_t SceneInput::next(Column& column) const {
    require_asset(column.pos < column.end, "missing scene field");
    return words[column.pos++];
}

void SceneInput::reference(char* dest, size_t capacity) {
    lookup(next(stack.back().refs), dest, capacity);
}

int32_t SceneInput::integer() {
    return static_cast<int32_t>(next(stack.back().ints));
}

float SceneInput::scalar() {
    const auto bits = next(stack.back().floats);
    float v;
    std::memcpy(&v, &bits, sizeof(v));
    return v;
}

int SceneInput::children() const {
    auto col = stack.back().groups;
    uint64_t count = 0;
    while (col.pos < col.end) count += next(col);
    require_asset(count <= (words.size() - cursor) / 6, "scene children");
    return static_cast<int>(count);
}

int SceneInput::group(int index, int count) const {
    const auto& col = stack.back().groups;
    require_asset(count > 0 && count <= 65536 && static_cast<size_t>(count) == col.end-col.pos &&
                  index >= 0 && index < count, "scene groups");
    return static_cast<int>(words[col.pos + index]);
}

int32_t BlockSource::integer() const { return scene ? scene->integer() : ReadIntFromFile(file); }
float BlockSource::scalar() const { return scene ? scene->scalar() : ReadFloatFromFile(file); }
int BlockSource::children() const { return scene ? scene->children() : ReadIntFromFile(file); }
void BlockSource::reference(char* dest, size_t capacity) const {
    if (scene) return scene->reference(dest, capacity);
    char id[32];
    ReadNameFromFile(id, file);
    require_asset(capacity >= sizeof(id), "reference");
    std::memcpy(dest, id, sizeof(id));
}
