#pragma once
#include <reht2/session/player.hpp>
#include <array>
#include <string>
#include <vector>

namespace reht2::session {
// USB keyboard page usage IDs. Only the adapter knows the OS event format.
enum class Key : unsigned {
    none, a=4,b,c,d,e,f,g,h,i,j,k,l,m,n,o,p,q,r,s,t,u,v,w,x,y,z,
    one=30,two,three,four,five,six,seven,eight,nine,zero,
    enter=40,esc,back,tab,space, f1=58,f2,f3,f4,f5,f6,f7,f8,f9,f10,f11,f12,
    pause=72,home=74,del=76,end,page_down,right,left,down,up,
    minus=86,plus,pad_enter,ctrl=224
};
constexpr unsigned code(Key k) { return static_cast<unsigned>(k); }
std::string key_name(Key);
std::optional<Key> parse_key(std::string_view);

enum class Action : unsigned {
    gas,brake,left,right,accept,park,horn,engine,up,down,first,reverse,
    lamps,wipers,camera,map,look_left,look_right,home,end,plus,minus,count
};
constexpr unsigned index(Action a) { return static_cast<unsigned>(a); }
std::string action_name(Action);
class Bindings {
public:
    static constexpr unsigned count=index(Action::count);
    Bindings();
    bool assign(Action,Key);
    Key get(Action a) const { return keys_.at(index(a)); }
    Key translate(Key physical) const noexcept;
    std::vector<std::string> help(bool manual,bool gog,bool career) const;
private:
    friend struct GameSettings;
    std::array<Key,count> keys_;
};

struct Keys {
    std::array<bool,225> held{};
    bool operator[](Key key) const { return held.at(code(key)); }
    void set(Key k) { held.at(code(k))=true; }
    static std::optional<Keys> parse(std::string_view,const Bindings&);
};

// One latch for the physical shifter. Keyboard autorepeat never advances it.
// Pedals remain continuous and a pad can still control a manual gearbox.
class Shifter {
public:
    void reset(const model::DriveState&) noexcept;
    bool press(Key,bool manual,bool gog,const model::VehicleSpec&,double speed,bool can_start=true) noexcept;
    model::TripInput pedals(KeyPedals&,const Keys&,double speed) const noexcept;
    model::TripInput couple(model::TripInput,bool manual) const noexcept;
    unsigned gear() const { return gear_; }
    bool off() const { return off_; }
private:
    unsigned gear_=1;
    bool off_=false;
};

} // namespace reht2::session
