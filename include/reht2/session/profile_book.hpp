#pragma once

#include <reht2/session/employment.hpp>

#include <array>
#include <map>

namespace reht2::session {

// Stable, locale-independent names. No name is interpreted as a filesystem path.
struct DriverOptions {
    unsigned emblem=0,portrait=0;
    std::array<unsigned,4> levels{100,100,100,100};
    bool valid() const noexcept;
};
enum class ExitTarget { menu, desktop };
enum class ExitChoice { cancel, discard, save };
enum class Screen { road, prompt, slots, menu, desktop };
enum class StoreResult { saved, occupied, invalid, full };

class ProfileBook {
public:
    using Bytes=std::vector<std::uint8_t>;
    struct Snapshot {
        std::string name;
        std::uint64_t sequence;
        Bytes data;
    };
    struct Profile {
        DriverOptions options;
        std::vector<Snapshot> named; // newest first, independent of the saved game clock
        std::optional<Snapshot> quick;
    };
    static constexpr unsigned max_drivers=32,max_slots=32,max_chars=32;
    static constexpr std::size_t limit=16*1024*1024;
    explicit ProfileBook(CompanyInputs key={}):inputs_(key) {}
    static std::optional<ProfileBook> decode(base::ByteView);
    static bool valid_file(base::ByteView bytes) { return decode(bytes).has_value(); }
    Bytes encode() const;
    bool accepts(CompanyInputs) const noexcept;
    const auto& profiles() const noexcept { return profiles_; }
    const auto& active() const noexcept { return active_; }
    const Profile* current() const noexcept;
    bool add(const std::string&);
    bool select(const std::string&);
    bool erase(const std::string&,bool confirm);
    bool configure(DriverOptions,bool confirm);
    const Snapshot* lookup(const std::string& slot) const;
    const Snapshot* quick() const;
    StoreResult save(const std::string& slot,const Employment&,bool overwrite=false);
    StoreResult quick_save(const Employment&);
    bool ask(ExitTarget);
    bool answer(ExitChoice);
    Screen screen() const noexcept { return screen_; }
private:
    StoreResult store(const std::string&,const Employment&,bool replace,bool quick);
    std::size_t size() const noexcept;
    CompanyInputs inputs_;
    std::uint64_t sequence_=0;
    std::map<std::string,Profile> profiles_;
    std::string active_;
    // Transient UI state never travels in a save.
    Screen screen_=Screen::road,after_save_=Screen::menu;
};

} // namespace reht2::session
