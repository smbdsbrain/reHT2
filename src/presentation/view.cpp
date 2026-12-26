#include <reht2/presentation/view.hpp>

#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
using model::Vec3;

float dot(Vec3 a, Vec3 b) {
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
}

Vec3 subtract(Vec3 a, Vec3 b) {
    return {a[0]-b[0], a[1]-b[1], a[2]-b[2]};
}

bool normalize(Vec3& v) {
    const auto length = std::sqrt(dot(v, v));
    if (!(length > 1e-6f) || !std::isfinite(length)) return false;
    for (auto& x : v) x /= length;
    return true;
}

} // namespace

void illuminate(Frame& frame,const model::WeatherFrame& weather,bool cabin) noexcept {
    frame.weather=weather;
    frame.cabin=cabin;
    frame.fog_start=static_cast<float>(weather.fog.near_m);
    frame.fog_end=std::max(frame.fog_start+1.f,static_cast<float>(weather.fog.far_m));
    for (unsigned i=0;i<3;++i) {
        frame.sky[i]=static_cast<float>(weather.flash ? .92 : weather.color.fog[i]);
        const auto light=.13+.63*weather.color.environment[i]+.65*weather.color.ambient[i];
        frame.tint[i]=static_cast<float>(weather.flash ? 1.65 : std::clamp(light,.13,1.14));
    }
}

Frame collect(const model::Scene& scene, const Vec3& eye, const Vec3& forward) {
    Frame frame;
    frame.commands.reserve(scene.meshes.size());
    for (std::size_t i = 0; i < scene.meshes.size(); ++i) {
        const auto& m = scene.meshes[i];
        frame.commands.push_back({static_cast<std::uint32_t>(i), m.material,
            scene.materials.at(m.material).pass, dot(subtract(m.center, eye), forward)});
    }
    std::sort(frame.commands.begin(), frame.commands.end(), [](const Command& a, const Command& b) {
        if (a.pass != b.pass) return a.pass < b.pass;
        if (a.pass == model::Pass::transparent && a.depth != b.depth) return a.depth > b.depth;
        if (a.material != b.material) return a.material < b.material;
        return a.mesh < b.mesh;
    });
    return frame;
}

std::optional<Frame> project(const model::Scene& scene, const model::Camera& camera, float aspect) {
    if (!(aspect > 0) || !std::isfinite(aspect) ||
        !(camera.vertical_degrees > 1 && camera.vertical_degrees < 175)) return std::nullopt;
    const auto eye = subtract(camera.eye, scene.origin);
    auto forward = subtract(camera.target, camera.eye);
    if (!normalize(forward)) return std::nullopt;
    Vec3 right{forward[1], -forward[0], 0};
    if (!normalize(right)) return std::nullopt;
    const Vec3 up{right[1]*forward[2], -right[0]*forward[2],
                  right[0]*forward[1] - right[1]*forward[0]};
    auto frame = collect(scene, eye, forward);
    const auto scale = 1.f / std::tan(camera.vertical_degrees * 0.00872664626f);
    constexpr float near_z = 0.25f, far_z = 1200;
    const float z = (far_z + near_z) / (far_z - near_z);
    for (std::size_t i = 0; i < 3; ++i) {
        frame.clip[4*i] = right[i] * scale / aspect;
        frame.clip[4*i+1] = up[i] * scale;
        frame.clip[4*i+2] = forward[i] * z;
        frame.clip[4*i+3] = forward[i];
    }
    frame.clip[12] = -dot(eye, right) * scale / aspect;
    frame.clip[13] = -dot(eye, up) * scale;
    frame.clip[14] = -dot(eye, forward) * z - 2 * near_z * far_z / (far_z - near_z);
    frame.clip[15] = -dot(eye, forward);
    return frame;
}

bool validate(const model::Scene& scene, const Frame& frame) {
    if (!(frame.fog_start < frame.fog_end) || frame.commands.size() != scene.meshes.size()) return false;
    for (auto v : frame.clip) if (!std::isfinite(v)) return false;
    for (const auto& m : scene.materials) {
        if (!m.width || !m.height || m.width > 2048 || m.height > 2048 ||
            m.rgba.size() != m.width * m.height * 4) return false;
    }
    std::vector<bool> seen(scene.meshes.size());
    const Command* last = nullptr;
    for (const auto& c : frame.commands) {
        if (c.mesh >= scene.meshes.size() || seen[c.mesh] || c.material >= scene.materials.size() ||
            c.pass != scene.materials[c.material].pass || !std::isfinite(c.depth)) return false;
        if (last && (c.pass < last->pass || (last->pass == model::Pass::transparent &&
                                             c.depth > last->depth))) return false;
        const auto& m = scene.meshes[c.mesh];
        if (m.material != c.material || m.vertices.empty() || m.vertices.size() > 65536 ||
            m.indices.empty() || m.indices.size() % 3 || m.indices.size() > 10000000) return false;
        for (auto index : m.indices) if (index >= m.vertices.size()) return false;
        seen[c.mesh] = true;
        last = &c;
    }
    return true;
}

bool tiled(const model::Material& m) noexcept {
    const auto pot = [](std::uint32_t n) { return n && !(n & (n - 1)); };
    return m.repeat && pot(m.width) && pot(m.height);
}

Costs costs(const model::Scene& scene, const Frame& frame) {
    Costs result;
    result.cpu = sizeof(scene) + sizeof(frame) + frame.commands.capacity() * sizeof(Command)
               + scene.meshes.capacity() * sizeof(model::Mesh)
               + scene.materials.capacity() * sizeof(model::Material);
    for (const auto& m : scene.materials) {
        result.cpu += m.rgba.capacity() + m.name.capacity() + 1;
        result.gpu += m.rgba.size();
    }
    for (const auto& m : scene.meshes) {
        result.cpu += m.vertices.capacity() * sizeof(model::Vertex) + m.indices.capacity() * 2;
        result.gpu += m.vertices.size() * sizeof(model::Vertex) + m.indices.size() * 2;
        result.triangles += m.indices.size() / 3;
    }
    return result;
}

} // namespace reht2::presentation
