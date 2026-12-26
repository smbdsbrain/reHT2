#pragma once
#include <reht2/base/reader.hpp>
#include <reht2/model/menu.hpp>
#include <reht2/model/display.hpp>
#include <reht2/model/dealer.hpp>
#include <reht2/session/keys.hpp>

namespace reht2::session {
struct GameSettings {
    static constexpr std::size_t file_size=40+4*Bindings::count;
    unsigned slot=21,variant=0,traffic=4,days=50,fair=60,quality=2;
    bool arcade=false,manual=false,gog=false,bonnet=false,mute=false,lite=false;
    model::Display display{};
    static constexpr std::size_t extended_size=file_size+20;
    Bindings bindings;
    std::vector<std::uint8_t> save() const;
    static std::optional<GameSettings> read(base::ByteView);
    static bool valid_file(base::ByteView bytes) { return read(bytes).has_value(); }
};
struct Choice {
    unsigned slot,variant,paint;
    std::string name;
};
std::vector<Choice> starters(const std::vector<model::VehicleSpec>&,const std::vector<model::Variant>&);
enum class Launch { waiting,start,resume,quit,play,demo,remove };
class Menu {
public:
    Menu(GameSettings,std::vector<Choice>,bool resume,bool career);
    bool elapse(unsigned ms) noexcept;
    unsigned preview() const noexcept { return preview_; }
    unsigned selected_mode() const noexcept { return candidate_; }
    unsigned live_mode() const noexcept { return preview_ ? candidate_ : draft_.display.mode; }
    void unavailable() noexcept;
    void leave_pointer() noexcept { hover_=0; delay_=0; }
    bool tip_visible() const noexcept { return hover_ && !delay_; }
    void language(bool english) noexcept { english_=english; }
    void key(Key,bool repeated=false);
    void pointer(double x,double y,int width,int height,bool click,unsigned clicks=1);
    void wheel(int direction);
    model::MenuView screen() const;
    void library(std::vector<std::string>,bool focus=false);
    void returned(std::vector<std::string>,bool success);
    void text(std::string_view);
    bool editing() const { return editing_; }
    const auto& pending() const { return pending_; }
    std::string recording() const { return armed_ ? name_ : std::string{}; }
    void close() { launch_=Launch::quit; }
    Launch launch() const { return launch_; }
    const GameSettings& result() const { return launch_==Launch::resume ? saved_ : draft_; }
    bool splash() const { return remaining_!=0; }
    bool capture() const { return capture_; }
private:
    bool has_movies_=false,editing_=false,armed_=false,confirm_=false;
    std::vector<std::string> films_;
    std::string previous_,name_,pending_,message_;
    void film_key(Key);
    void walk(int step);
    void activate(int direction);
    void select(unsigned section);
    void open(bool enter);
    bool enabled(unsigned section) const;
    unsigned count() const;
    unsigned offset() const;
    unsigned preview_=0,candidate_=0,delay_=0,hover_=0;
    bool english_=false,failed_=false;
    GameSettings saved_,draft_;
    std::vector<Choice> choices_;
    unsigned section_=0,row_=0,vehicle_=0,scroll_=0,remaining_=1100;
    bool resume_,career_,inside_=false,capture_=false,conflict_=false;
    Launch launch_=Launch::waiting;
};
} // namespace reht2::session
