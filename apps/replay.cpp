#include "drive.hpp"

#include <reht2/adapters/memory.hpp>
#include <reht2/session/session.hpp>

#include <charconv>
#include <filesystem>
#include <iostream>
#include <string_view>

namespace {
constexpr auto usage = "reht2_replay [--seed UINT32] [--input BITS]\n"
                       "Each 0 or 1 represents one tick with the button released or pressed.\n"
                       "reht2_replay --drive FILE [--frames none|30|60|120|irregular]\n"
                       "             [--data ROOT] [--trace]\n"
                       "Drive output: JSON summary, or CSV per tick with --trace.\n";

bool parse_seed(std::string_view text, std::uint32_t& seed) {
    const auto* end = text.data() + text.size();
    const auto parsed = std::from_chars(text.data(), end, seed);
    return parsed.ec == std::errc{} && parsed.ptr == end;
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
    if (args.size() > 1 && args[1] == "--drive") return drive_replay(args);
    std::uint32_t seed = 1;
    std::string_view buttons = "01100110";
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string_view arg = args[i];
        if (arg == "--help") {
            std::cout << usage;
            return 0;
        }
        if (arg == "--input" && i + 1 < args.size()) {
            buttons = args[++i];
        } else if (arg == "--seed" && i + 1 < args.size()) {
            if (!parse_seed(args[++i], seed)) {
                std::cerr << "Invalid unsigned 32-bit seed\n";
                return 2;
            }
        } else {
            std::cerr << usage;
            return 2;
        }
    }

    reht2::adapters::MemoryInput input(buttons);
    reht2::session::Session session(seed);
    for (;;) {
        const auto sample = session.advance(input);
        if (sample == reht2::ports::Sample::invalid) {
            std::cerr << "Invalid button at tick " << session.state().tick << '\n';
            return 2;
        }
        if (sample == reht2::ports::Sample::end) {
            break;
        }
    }
    const auto& state = session.state();
    std::cout << "ticks=" << state.tick << " held=" << state.held_ticks
              << " presses=" << state.presses << " down=" << state.pressed
              << " rng=" << state.rng << '\n';
    return 0;
} catch (const std::filesystem::filesystem_error&) {
    std::cerr << "Invalid path or file error\n";
    return 1;
} catch (const std::bad_alloc&) {
    std::cerr << "Out of memory\n";
    return 1;
}
