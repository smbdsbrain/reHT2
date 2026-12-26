#include <reht2/session/drive.hpp>

#include <array>
#include <charconv>

namespace reht2::session {
namespace {

template<class Int>
bool number(std::string_view text, Int& value, int base = 10) {
    if (text.empty()) return false;
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, base);
    return result.ec == std::errc{} && result.ptr == end;
}

using Fields = std::array<std::string_view, 4>;

std::size_t split(std::string_view line, Fields& fields) {
    line = line.substr(0, line.find('#'));
    std::size_t n = 0;
    constexpr auto space = " \t\r";
    while (!line.empty()) {
        const auto start = line.find_first_not_of(space);
        if (start == line.npos) break;
        if (n == fields.size()) return n + 1;
        line.remove_prefix(start);
        const auto end = line.find_first_of(space);
        fields[n++] = line.substr(0, end);
        if (end == line.npos) break;
        line.remove_prefix(end);
    }
    return n;
}

} // namespace

std::variant<DriveReplay, ReplayError> parse_drive(std::string_view text) {
    if (text.size() > DriveReplay::max_bytes) return ReplayError{1, "file too large"};
    DriveReplay plan;
    std::size_t line = 0, row = 0;
    std::uint32_t remaining = DriveReplay::max_ticks;
    while (!text.empty()) {
        ++line;
        const auto end = text.find('\n');
        Fields f{};
        const auto n = split(text.substr(0, end), f);
        text.remove_prefix(end == text.npos ? text.size() : end + 1);
        if (!n) continue;
        switch (row++) {
        case 0:
            if (n != 2 || f[0] != "REHT2-DRIVE" || f[1] != "1")
                return ReplayError{line, "unsupported replay version"};
            break;
        case 1:
            plan.keyboard = n==4 && (f[1]=="keys-v1" || f[1]=="keys-v2");
            if (plan.keyboard && f[1]=="keys-v2") plan.response=Keyboard::v2;
            if (n != 4 || f[0] != "profile" || (!plan.keyboard && f[1] != "flat-v1") ||
                !number(f[2], plan.time.numerator) || !number(f[3], plan.time.denominator) ||
                (plan.keyboard && plan.time.denominator!=120) ||
                !plan.time.valid()) return ReplayError{line, "unsupported time profile"};
            break;
        case 2:
            if (n == 2 && f[0] == "vehicle" && f[1] == "synthetic-v1") break;
            if (n != 4 || f[0] != "vehicle" || f[1] != "tech2416-way1" || f[2].size() != 16 ||
                !number(f[2], plan.tech_key, 16) || !number(f[3], plan.slot))
                return ReplayError{line, "invalid vehicle reference"};
            plan.synthetic = false;
            break;
        case 3:
            if (n==4 && plan.keyboard && f[2]=="payload_kg") {
                if (!number(f[3], plan.payload_kg) || plan.payload_kg>8000)
                    return ReplayError{line, "invalid payload"};
            } else if (n!=2) return ReplayError{line, "invalid initial state"};
            if (f[0] != "speed_mm_s" || !number(f[1], plan.speed_mm_s) ||
                plan.speed_mm_s < -100000 || plan.speed_mm_s > 100000)
                return ReplayError{line, "invalid initial speed"};
            break;
        default: {
            ControlRun run{};
            if (n != (plan.keyboard ? 2u : 4u) || !number(f[0], run.ticks) ||
                !run.ticks || run.ticks > remaining)
                return ReplayError{line, "invalid tick count or command length"};
            if (plan.keyboard) {
                if (f[1]=="Up") run.key=DriveKey::up;
                else if (f[1]=="Ctrl+Up") run.key=DriveKey::kickdown;
                else if (f[1]=="Down") run.key=DriveKey::down;
                else if (f[1]!="Release") return ReplayError{line, "invalid key"};
            } else {
                if (f[1] == "D") run.input.selector = model::Selector::drive;
                else if (f[1] == "R") run.input.selector = model::Selector::reverse;
                else if (f[1] != "N") return ReplayError{line, "invalid selector"};
                if (!number(f[2], run.input.throttle) || !number(f[3], run.input.brake) ||
                    !run.input.valid()) return ReplayError{line, "invalid pedal value"};
            }
            remaining -= run.ticks;
            plan.runs.push_back(run);
            break;
        }
        }
    }
    if (plan.runs.empty()) return ReplayError{line + 1, "incomplete replay"};
    return plan;
}

} // namespace reht2::session
