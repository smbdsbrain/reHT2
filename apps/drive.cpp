#include "drive.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/session/drive.hpp>

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <optional>
#include <utility>

namespace {

using namespace reht2;
namespace fs = std::filesystem;

int error(const char* reason, int code = 2) {
    std::cerr << "Drive replay: " << reason << '\n';
    return code;
}

std::optional<model::VehicleSpec> local_vehicle(const fs::path& root,
                                                const session::DriveReplay& plan) {
    auto directory = adapters::open_directory(root);
    if (const auto* e = std::get_if<base::Diagnostic>(&directory)) {
        std::cerr << "Data directory: " << e->reason << '\n';
        return std::nullopt;
    }
    const auto& store = std::get<std::unique_ptr<ports::IReadStore>>(directory);
    auto catalog = assets::load_catalog(*store);
    if (const auto* e = std::get_if<base::Diagnostic>(&catalog)) {
        std::cerr << e->path << ':' << e->offset << ": " << e->field << ' ' << e->reason << '\n';
        return std::nullopt;
    }
    auto& data = std::get<assets::Catalog>(catalog);
    if (plan.tech_key != data.tech_key || plan.slot >= data.vehicles.size()) {
        std::cerr << "Drive replay: TECH key mismatch or slot out of range\n";
        return std::nullopt;
    }
    return std::move(data.vehicles[plan.slot]);
}

std::uint64_t frame_delta(std::string_view mode, std::uint64_t frame) {
    if (mode == "irregular") {
        constexpr std::uint64_t ns[]{1000000, 0, 18000000, 43000000, 7000000, 200000000, 9000000};
        return ns[static_cast<std::size_t>(frame % 7)];
    }
    const auto fps = mode == "30" ? 30u : mode == "60" ? 60u : 120u;
    return (frame + 1) * 1000000000 / fps - frame * 1000000000 / fps;
}

void sample(const model::DriveState& s, model::DriverInput input) {
    constexpr char selectors[] = "RND";
    std::cout << s.tick << ',' << selectors[static_cast<unsigned>(input.selector)] << ','
              << input.throttle << ',' << input.brake << ',' << s.gear << ',' << s.events << ','
              << s.position_m << ',' << s.speed_m_s << ',' << s.rpm << '\n';
}

} // namespace

int drive_replay(const std::vector<std::string>& args) {
    if (args.size() < 3) return error("expected --drive FILE");
    std::string_view frames = "none";
    bool trace = false;
    fs::path root;
    for (std::size_t i = 3; i < args.size(); ++i) {
        if (args[i] == "--data" && i + 1 < args.size()) root = fs::u8path(args[++i]);
        else if (args[i] == "--frames" && i + 1 < args.size()) frames = args[++i];
        else if (args[i] == "--trace") trace = true;
        else return error("unknown or incomplete argument");
    }
    if (frames != "none" && frames != "30" && frames != "60" &&
        frames != "120" && frames != "irregular") return error("invalid frame cadence");

    std::ifstream file(fs::u8path(args[2]), std::ios::binary);
    if (!file) return error("cannot open replay", 1);
    std::string text(session::DriveReplay::max_bytes + 1, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (file.bad()) return error("cannot read replay", 1);
    text.resize(static_cast<std::size_t>(file.gcount()));
    auto result = session::parse_drive(text);
    if (const auto* e = std::get_if<session::ReplayError>(&result)) {
        std::cerr << "Drive replay line " << e->line << ": " << e->reason << '\n';
        return 2;
    }
    auto plan = std::get<session::DriveReplay>(std::move(result));
    if (plan.synthetic && !root.empty()) return error("synthetic replay does not take --data");
    if (!plan.synthetic && root.empty()) return error("TECH replay requires --data ROOT");
    auto vehicle = plan.synthetic ? std::optional{session::synthetic_vehicle()} : local_vehicle(root, plan);
    if (!vehicle) return 1;

    const auto time = plan.time;
    const auto slot = plan.slot;
    const auto key = plan.tech_key;
    const auto initial = plan.speed_mm_s;
    const auto synthetic = plan.synthetic;
    const auto profile = !plan.keyboard ? "flat-v1" :
                         plan.response==session::Keyboard::v2 ? "keys-v2" : "keys-v1";
    auto run = session::DriveSession::create(std::move(plan), std::move(*vehicle));
    if (!run) return error("invalid vehicle or time profile", 1);
    session::FrameClock clock(time);
    std::uint64_t frame = 0, shifts = 0, starts = 0, stops = 0;
    std::cout.imbue(std::locale::classic());
    std::cout << std::setprecision(std::numeric_limits<double>::max_digits10);
    if (trace) std::cout << "tick,selector,throttle,brake,gear,events,position_m,speed_m_s,rpm\n";
    while (!run->done()) {
        std::uint64_t steps = 1;
        if (frames != "none") {
            const auto due = clock.advance(frame_delta(frames, frame++), 8);
            if (!due) return error("time overflow", 1);
            steps = *due;
        }
        for (std::uint64_t i = 0; i < steps && !run->done(); ++i) {
            if (!run->advance()) return error("invalid simulation step", 1);
            const auto& s = run->state();
            if (s.events & model::shifted) ++shifts;
            if (s.events & model::started) ++starts;
            if (s.events & model::stopped) ++stops;
            if (trace) sample(s, run->last_input());
        }
    }
    if (!trace) {
        const auto& s = run->state();
        std::cout << "{\"version\":1,\"profile\":\"" << profile << "\",\"dt_num\":" << time.numerator
                  << ",\"dt_den\":" << time.denominator << ",\"vehicle\":\""
                  << (synthetic ? "synthetic-v1" : "tech2416-way1") << "\",\"slot\":" << slot;
        if (!synthetic) std::cout << ",\"tech_key\":\"" << std::hex << std::setw(16)
                                  << std::setfill('0') << key << std::dec << '"';
        std::cout << ",\"initial_mm_s\":" << initial << ",\"ticks\":" << s.tick
                  << ",\"gear\":" << s.gear << ",\"position_m\":" << s.position_m
                  << ",\"speed_m_s\":" << s.speed_m_s << ",\"rpm\":" << s.rpm
                  << ",\"shifts\":" << shifts << ",\"starts\":" << starts
                  << ",\"stops\":" << stops << "}\n";
    }
    return std::cout.flush() ? 0 : 1;
}
