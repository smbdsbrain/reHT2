#pragma once

#include <reht2/sim/patrol.hpp>
#include <string_view>

namespace reht2::sim {

// The road reports a marker for every frame in the owning room. Keep
// distinct markers only. A second room can carry the same marker.
class Manifest;
class Access {
public:
    enum class Event { none, warn, enter, clear, disabled, admit };
    static constexpr unsigned town=10, message=87;
    static constexpr bool destination(std::string_view gate) noexcept { return gate=="1000"; }

    static bool permits(const Manifest&,unsigned tick) noexcept;
    Event visit(unsigned marker,bool permit,bool disabled,PatrolLog&,unsigned now) noexcept;
    unsigned current() const noexcept { return current_; }
    unsigned previous() const noexcept { return previous_; }
    unsigned earlier() const noexcept { return earlier_; }
    bool latched() const noexcept { return latched_; }
    bool notice() const noexcept { return latched_ && current_==2 && previous_==3; }
    unsigned since() const noexcept { return since_; }
    unsigned last_warning() const noexcept { return last_warning_; }
    unsigned changes() const noexcept { return changes_; }
    unsigned warnings() const noexcept { return warnings_; }
    unsigned violations() const noexcept { return violations_; }
    unsigned admitted() const noexcept { return admitted_; }
    unsigned cleared() const noexcept { return cleared_; }
    unsigned disabled() const noexcept { return disabled_; }
private:
    unsigned current_=0,previous_=0,earlier_=0,since_=0;
    unsigned last_warning_=0,changes_=0,warnings_=0,violations_=0,admitted_=0,cleared_=0,disabled_=0;
    bool latched_=false;
};

} // namespace reht2::sim
