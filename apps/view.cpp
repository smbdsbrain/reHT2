#include "view.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/assets/atlas.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/assets/weather.hpp>
#include <reht2/sim/weather.hpp>
#include <charconv>

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace {

using namespace reht2;
namespace fs = std::filesystem;

template<class T> T checked(base::Result<T> result) {
    if (auto* error = std::get_if<base::Diagnostic>(&result)) throw *error;
    return std::get<T>(std::move(result));
}

void key(std::uint64_t value) {
    std::cout << '"' << std::hex << std::setfill('0') << std::setw(16) << value << std::dec << '"';
}

#ifdef REHT2_GLES2
void metrics(const view::Metrics& m) {
    std::cout << "\"gles\":{\"version\":" << std::quoted(m.version)
              << ",\"renderer\":" << std::quoted(m.renderer)
              << ",\"fragment_highp_bits\":" << m.highp_bits << ",\"fragment_precision\":\"mediump\""
              << ",\"max_texture\":" << m.max_texture << ",\"depth_bits\":" << m.depth_bits
              << ",\"width\":" << m.width << ",\"height\":" << m.height
              << ",\"resets\":" << m.resets << ",\"frames\":" << m.frames
              << ",\"p50_ms\":" << m.p50 << ",\"p95_ms\":" << m.p95 << ",\"p99_ms\":" << m.p99
              << ",\"non_sky_pixels\":" << m.changed_pixels << '}';
}
#endif

struct Viewer {
    std::string scene;
    std::optional<unsigned> slot;
    unsigned quality=0;
    bool interior=false;
    assets::Selection pick;
    bool accept(const std::vector<std::string>& args,std::size_t& i) {
        const auto& k=args[i];
        auto text=[&]() -> const std::string& {
            if (++i==args.size() || args[i].empty()) throw std::invalid_argument("missing scene option");
            return args[i];
        };
        auto number=[&](unsigned limit) {
            unsigned n=0;
            const auto& s=text();
            const auto result=std::from_chars(s.data(),s.data()+s.size(),n);
            if (result.ec!=std::errc{} || result.ptr!=s.data()+s.size() || n>limit)
                throw std::invalid_argument("invalid scene option");
            return n;
        };
        if (k=="--scene") scene=text();
        else if (k=="--root") pick.root=text();
        else if (k=="--vehicle") slot=number(79);
        else if (k=="--interior") interior=true;
        else if (k=="--quality") quality=number(3);
        else if (k=="--level") pick.level=number(2);
        else if (k=="--distance") pick.distance=static_cast<float>(number(5000));
        else if (k=="--damage") pick.damage=number(4);
        else if (k=="--night") pick.night=true;
        else return false;
        return true;
    }

    int show(const ports::IReadStore& source,bool headless,bool benchmark,const fs::path& capture) {
        if (slot) {
            if (!scene.empty() || !pick.root.empty()) throw std::invalid_argument("ambiguous root");
            const auto catalog=checked(assets::load_catalog(source));
            if (*slot>=catalog.vehicles.size()) throw std::invalid_argument("slot out of range");
            scene=interior ? "common/cabines" : "common/trucks";
            pick.root=interior ? checked(assets::cockpit_name(source,*slot)) : catalog.vehicles[*slot].key;
        } else if (interior) throw std::invalid_argument("--interior requires --vehicle");
        if (scene.empty()) scene="env/bf";
        auto visual=checked(assets::load_visual(source,scene,quality,pick));
        auto& world=visual.scene;
        model::Camera camera{};
        const auto& lo=visual.low;
        const auto& hi=visual.high;
        const bool map=scene.substr(0,7)!="common/";
        for (unsigned i=0;i<3;++i) camera.target[i]=(lo[i]+hi[i])*.5f;
        const auto span=std::max({hi[0]-lo[0],hi[1]-lo[1],hi[2]-lo[2],.75f});
        if (interior) camera={{0,0,0},{0,1,-.16f},68};
        else {
            const auto range=map ? std::min(185.f,span*.58f) : span;
            camera.eye={camera.target[0]-.67f*range,camera.target[1]-.81f*range,
                        camera.target[2]+(map ? .79f : .27f)*range};
            camera.vertical_degrees=map ? 64.f : 48.f;
        }
        auto frame=presentation::project(world,camera,16.f/9).value();
        std::optional<model::WeatherFrame> lighting;
        if (pick.night) {
            auto climate=checked(assets::load_climate(source));
            climate.settings.start_seconds=7200;
            climate.settings.fair=100;
            lighting=sim::Weather::create(climate).value().frame();
            presentation::illuminate(frame,*lighting,interior);
        }
        if (!presentation::validate(world,frame)) throw std::runtime_error("invalid visual model");
        const auto cost=presentation::costs(world,frame);
#ifdef REHT2_GLES2
        view::Metrics graphics;
        if (!headless) graphics=view::render(world,camera,benchmark,capture,lighting ? &*lighting : nullptr);
#else
        (void)headless; (void)benchmark; (void)capture;
#endif
        std::cout << "{\"profile\":\"visual-v1\",\"scene\":" << std::quoted(scene)
                  << ",\"root\":" << std::quoted(pick.root) << ",\"quality\":" << quality
                  << ",\"level\":" << pick.level << ",\"distance\":" << pick.distance
                  << ",\"damage\":" << pick.damage << ",\"night\":" << pick.night
                  << ",\"triangles\":" << cost.triangles << ",\"materials\":" << world.materials.size()
                  << ",\"batches\":" << world.meshes.size() << ",\"local\":" << visual.instances
                  << ",\"shared\":" << visual.shared << ",\"unresolved\":" << visual.unresolved
                  << ",\"switches\":" << visual.switches << ",\"cpu_bytes\":" << cost.cpu
                  << ",\"gpu_bytes\":" << cost.gpu << ",\"peak_rss_bytes\":" << view::peak_rss();
#ifdef REHT2_GLES2
        if (!headless) { std::cout << ','; metrics(graphics); }
#endif
        std::cout << "}\n";
        return 0;
    }
};

int run(const std::vector<std::string>& args) {
    fs::path root, capture;
    Viewer viewer;
    bool visual=false;
    std::string camera_name = "bf";
    bool headless = false, benchmark = false, test = false;
    for (std::size_t i = 1; i < args.size(); ++i) {
        if (viewer.accept(args,i)) { visual=true; continue; }
        if (args[i] == "--data" && i + 1 < args.size()) root = fs::u8path(args[++i]);
        else if (args[i] == "--capture" && i + 1 < args.size()) capture = fs::u8path(args[++i]);
        else if (args[i] == "--camera" && i + 1 < args.size()) camera_name = args[++i];
        else if (args[i] == "--headless") headless = true;
        else if (args[i] == "--benchmark") benchmark = true;
        else if (args[i] == "--self-test") test = true;
        else if (args[i] == "--help") {
            std::cout << "reht2_view --data ROOT [--camera bf|road] [--headless | --benchmark] [--capture FILE.bmp]\n"
                         "reht2_view --data ROOT [--scene env/af --root NAME | --vehicle SLOT [--interior]]\n"
                         "  [--quality 0..2 (3 for trucks)] [--level 0..2] [--distance M] [--damage 0..4] [--night]\n"
                         "reht2_view --self-test\n"
                         "Move WASD/QE, rotate arrows or left drag, Shift fast, R home, C context reset, Esc quit.\n";
            return 0;
        } else throw std::invalid_argument("unknown or incomplete argument");
    }
    if ((test && args.size() != 2) || (headless && (benchmark || !capture.empty())))
        throw std::invalid_argument("conflicting modes");
#ifndef REHT2_GLES2
    if (benchmark || test || !capture.empty()) throw std::invalid_argument("build with REHT2_GLES2=ON");
    headless = true;
#else
    if (test) {
        const auto report = view::self_test();
        std::cout << "{\"self_test\":true,";
        metrics(report);
        std::cout << "}\n";
        return 0;
    }
#endif
    if (root.empty()) throw std::invalid_argument("expected --data ROOT");
    model::Camera camera{{27,3580,6}, {50,3605,4}, 60};
    if (camera_name == "road") camera = {{44,3571,5.3f}, {72,3600,4}, 60};
    else if (camera_name != "bf") throw std::invalid_argument("unknown camera");
    if (!capture.empty()) {
        const auto out = fs::weakly_canonical(fs::absolute(capture));
        if (fs::exists(capture) || fs::is_symlink(capture))
            throw std::invalid_argument("choose a new capture file outside the installation");
        for (auto dir = out.parent_path(); ; dir = dir.parent_path()) {
            if (fs::equivalent(dir, root)) throw std::invalid_argument("capture inside installation");
            if (dir == dir.root_path()) break;
        }
    }
    const auto store = checked(adapters::open_directory(root));
    if (visual && camera_name!="bf") throw std::invalid_argument("legacy camera with visual model");
    if (visual) return viewer.show(*store,headless,benchmark,capture);
    const auto headers = checked(assets::scan_headers(*store));
    const auto section = checked(assets::load_section(*store, "bf", {0, 3500, 0}));
    const auto& scene = section.scene;
    const auto frame = presentation::project(scene, camera, 16.f / 9).value();
    if (!presentation::validate(scene, frame)) throw std::runtime_error("invalid scene commands");
    const auto cost = presentation::costs(scene, frame);
    auto temporary = section.temporary_bytes;
    std::uint64_t read_bytes = section.input_bytes;
    for (const auto& entry : headers) {
        const auto bytes = static_cast<std::size_t>(entry.second.words) * 4;
        read_bytes += bytes;
        temporary = std::max(temporary, bytes);
    }
#ifdef REHT2_GLES2
    view::Metrics graphics;
    if (!headless) graphics = view::render(scene, camera, benchmark, capture);
    if (!capture.empty() || benchmark)
        temporary = std::max(temporary, std::size_t{4} * graphics.width * graphics.height);
#else
    (void)headless;
#endif
    std::cout << "{\"version\":1,\"section\":\"bf\",\"camera\":" << std::quoted(camera_name)
              << ",\"eye\":[" << camera.eye[0] << ',' << camera.eye[1] << ',' << camera.eye[2]
              << "],\"target\":[" << camera.target[0] << ',' << camera.target[1] << ',' << camera.target[2]
              << "],\"vertical_fov\":" << camera.vertical_degrees << ",\"headers\":{";
    bool first = true;
    for (const auto& pair : headers) {
        if (!first) std::cout << ',';
        first = false;
        const auto& h = pair.second;
        std::cout << std::quoted(pair.first) << ":[" << h.words << ',' << h.material_words
                  << ',' << h.node_words << ',' << h.materials << ']';
    }
    std::cout << "},\"node_counts\":{";
    first = true;
    for (const auto& item : section.nodes) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << '"' << item.first << "\":" << item.second;
    }
    std::cout << "},\"external\":{";
    first = true;
    for (const auto& item : section.external) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << std::quoted(item.first) << ':' << item.second;
    }
    std::cout << "},\"instances\":" << section.instances << ",\"geometry_key\":";
    key(section.geometry_key);
    std::cout << ",\"res_key\":";
    key(section.archive_key);
    std::cout << ",\"materials\":[";
    for (std::size_t i = 0; i < scene.materials.size(); ++i) {
        if (i) std::cout << ',';
        const auto& m = scene.materials[i];
        std::cout << "{\"name\":" << std::quoted(m.name) << ",\"slot\":" << m.slot
                  << ",\"width\":" << m.width << ",\"height\":" << m.height << ",\"key\":";
        key(section.material_keys[i]);
        std::cout << '}';
    }
    std::cout << "],\"commands\":[";
    first = true;
    for (const auto& c : frame.commands) {
        if (!first) std::cout << ',';
        first = false;
        const auto& m = scene.meshes[c.mesh];
        std::cout << '[' << c.mesh << ',' << scene.materials[c.material].slot << ','
                  << static_cast<int>(c.pass) << ',' << m.vertices.size() << ',' << m.indices.size() << ']';
    }
    std::cout << "],\"triangles\":" << cost.triangles << ",\"batches\":" << frame.commands.size()
              << ",\"read_bytes\":" << read_bytes << ",\"cpu_bytes\":" << cost.cpu
              << ",\"temporary_bytes\":" << temporary
              << ",\"gpu_bytes\":" << cost.gpu << ",\"peak_rss_bytes\":" << view::peak_rss();
#ifdef REHT2_GLES2
    if (!headless) {
        std::cout << ',';
        metrics(graphics);
    }
#endif
    std::cout << "}\n";
    return 0;
}

} // namespace

#ifdef _MSC_VER
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
try {
    std::vector<std::string> args;
    for (int i = 0; i < argc; ++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    return run(args);
} catch (const reht2::base::Diagnostic& e) {
    std::cerr << e.path << ':' << e.offset << ": " << e.field << ' ' << e.reason << '\n';
    return 1;
} catch (const std::invalid_argument& e) {
    std::cerr << e.what() << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
