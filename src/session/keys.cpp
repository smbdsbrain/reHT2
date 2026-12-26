#include <reht2/session/keys.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
using K=Key;
using A=Action;
constexpr std::array<K,Bindings::count> factory{
    K::up,K::down,K::left,K::right,K::enter,K::b,K::h,K::space,K::a,K::z,K::s,K::x,
    K::l,K::w,K::v,K::tab,K::del,K::page_down,K::home,K::end,K::plus,K::minus
};
constexpr std::array<K,18> road_keys{
    K::f5,K::f6,K::f7,K::f8,K::f9,K::f10,K::f11,K::f12,
    K::zero,K::one,K::two,K::three,K::four,K::five,K::six,K::seven,K::eight,K::t
};
constexpr const char* labels[]={
    "ГАЗ","ТОРМОЗ","ВЛЕВО","ВПРАВО","ПОДТВЕРЖДЕНИЕ","РУЧНИК","СИГНАЛ","ДВИГАТЕЛЬ","ПЕРЕДАЧА ВВЕРХ",
    "ПЕРЕДАЧА ВНИЗ","ПЕРВАЯ","ЗАДНИЙ ХОД","ФАРЫ","ДВОРНИКИ","КАМЕРА","КАРТА","ВЗГЛЯД ВЛЕВО",
    "ВЗГЛЯД ВПРАВО","МАСШТАБ HOME","МАСШТАБ END","ЗАГРУЗКА","СБРОС ГРУЗА"
};
static_assert(sizeof(labels)/sizeof(*labels)==Bindings::count);
constexpr std::pair<K,const char*> names[]{
    {K::enter,"ENTER"},{K::esc,"ESC"},{K::back,"BACKSPACE"},{K::tab,"TAB"},{K::space,"SPACE"},
    {K::home,"HOME"},{K::end,"END"},{K::page_down,"PGDN"},{K::del,"DEL"},
    {K::right,"RIGHT"},{K::left,"LEFT"},{K::down,"DOWN"},{K::up,"UP"},
    {K::minus,"NUM-"},{K::plus,"NUM+"},{K::pad_enter,"NUMENTER"},{K::ctrl,"CTRL"},{K::pause,"PAUSE"}
};
bool allowed(K k) {
    if (std::find(factory.begin(),factory.end(),k)!=factory.end()) return true;
    return k==K::d || k==K::e || k==K::f || k==K::g || k==K::k || k==K::n || k==K::q || k==K::u;
}
}
std::string key_name(Key k) {
    if (k>=K::a && k<=K::z) return std::string(1,static_cast<char>('A'+code(k)-code(K::a)));
    if (k>=K::one && k<=K::zero) return std::to_string((code(k)-code(K::one)+1)%10);
    if (k>=K::f1 && k<=K::f12) return "F"+std::to_string(code(k)-code(K::f1)+1);
    for (auto entry:names) if (entry.first==k) return entry.second;
    return {};
}
std::optional<Key> parse_key(std::string_view s) {
    if (s.empty()) return {};
    for (unsigned i=1;i<=code(K::ctrl);++i)
        if (key_name(static_cast<K>(i))==s) return static_cast<K>(i);
    return {};
}
std::string action_name(Action a) { return a<A::count ? labels[index(a)] : ""; }
Bindings::Bindings() : keys_(factory) {}
bool Bindings::assign(Action a,K key) {
    if (a>=A::count || !allowed(key)) return false;
    auto& old=keys_[index(a)];
    if (key!=old && std::find(keys_.begin(),keys_.end(),key)!=keys_.end()) return false;
    old=key;
    return true;
}
Key Bindings::translate(Key k) const noexcept {
    const auto it=std::find(keys_.begin(),keys_.end(),k);
    if (it!=keys_.end()) return factory[static_cast<std::size_t>(it-keys_.begin())];
    return allowed(k) ? K::none : k;
}
std::vector<std::string> Bindings::help(bool manual,bool gog,bool career) const {
    auto show=[&](A a){return key_name(get(a));};
    return {
        "01 / CONTROLS",
        show(A::gas)+" GAS  "+show(A::brake)+" BRAKE  "+show(A::left)+" / "+show(A::right)+" STEER",
        "CTRL BOOST   "+show(A::park)+" PARK   "+show(A::engine)+" ENGINE",
        show(A::accept)+" CONFIRM    "+show(A::plus)+" LOAD   "+show(A::minus)+" DROP",
        (manual ? show(A::up)+" UP  "+show(A::down)+" DOWN  "+(gog ? show(A::first)+" FIRST  " : "") : "AUTO  ")+show(A::reverse)+" REVERSE",
        show(A::lamps)+" LIGHT  "+show(A::wipers)+" WIPER  "+show(A::horn)+" HORN",
        show(A::camera)+" VIEW   "+show(A::look_left)+" / "+show(A::look_right)+" LOOK   "+show(A::map)+" MAP",
        show(A::home)+(gog ? " ZOOM IN  " : " ZOOM OUT  ")+show(A::end)+(gog ? " ZOOM OUT" : " ZOOM IN"),
        career ? "I JOBS  Y CARS  F4 CREW  SHIFT F4 FIRM  T RIG" : "F2 F3 F4 COMPANY / TRUCK / ACCOUNTS",
        "F5 CB   F6 CALL   F7 BACK   F11 CONFIRM",
        "F8 SERVICE  F9 FULL  F10 PAY  F12 SOS",
        "PAUSE STOP     R RESTART     ESC QUIT"
    };
}
std::optional<Keys> Keys::parse(std::string_view input,const Bindings& bindings) {
    Keys out;
    if (input=="-") return out;
    for (;;) {
        const auto sep=input.find(',');
        const auto key=parse_key(input.substr(0,sep));
        if (!key) return {};
        const auto logical=bindings.translate(*key);
        if (logical!=K::none) out.set(logical);
        if (sep==input.npos) return out;
        input.remove_prefix(sep+1);
    }
}
void Shifter::reset(const model::DriveState& s) noexcept {
    gear_=s.target ? s.target : s.gear;
    off_=s.ignition_off;
}
bool Shifter::press(Key k,bool manual,bool gog,const model::VehicleSpec& spec,double speed,bool can_start) noexcept {
    if (k==K::space) {
        if (off_ && !can_start) return false;
        off_=!off_;
        return true;
    }
    if (!std::isfinite(speed) || spec.num_gear_raw<2 || spec.num_gear_raw>=spec.ratios.size()) return false;
    if (k==K::x) {
        if (speed!=0) return false;
        gear_=gear_==0 ? 2 : 0;
        return true;
    }
    if (!manual) return false;
    if (k==K::s && gog && speed>=0) gear_=2;
    else if (k==K::a && gear_<spec.num_gear_raw && speed>=0) ++gear_;
    else if (k==K::z && gear_>1) --gear_;
    else return false;
    return true;
}
model::TripInput Shifter::pedals(KeyPedals& filter,const Keys& k,double speed) const noexcept {
    const bool ctrl=k[K::ctrl];
    auto cmd=keyboard(filter,{k[K::left],k[K::right],k[K::up],k[K::down],ctrl,false,false,false,k[K::h]},
                      gear_==0 ? -speed : speed);
    if (ctrl) cmd.steer=(int(k[K::left])-int(k[K::right]))*1000;
    return cmd;
}
model::TripInput Shifter::couple(model::TripInput cmd,bool manual) const noexcept {
    auto& p=cmd.pedals;
    p.ignition_off=off_;
    if (!gear_) p.selector=model::Selector::reverse;
    else if (manual) {
        p.selector=gear_==1 ? model::Selector::neutral : model::Selector::drive;
        p.manual=gear_;
    }
    if (off_) p.throttle=0;
    return cmd;
}

bool HeldControls::active() const noexcept {
    return mask || service || pedals.recent_ || pedals.brake_ || pedals.throttle_ticks_;
}

HeldControls HeldControls::capture(const Keys& held,const KeyPedals& keys,const Shifter& lever) noexcept {
    HeldControls out;
    for (unsigned i=0;i<factory.size();++i) if (held[factory[i]]) out.mask|=1u<<i;
    if (held[K::ctrl]) out.mask|=1u<<22;
    if (held[K::back]) out.mask|=1u<<23;
    for (unsigned i=0;i<road_keys.size();++i) if (held[road_keys[i]]) out.service|=1u<<i;
    out.gear=lever.gear();
    out.off=lever.off();
    out.pedals=keys;
    return out;
}

void HeldControls::apply(Keys& held,KeyPedals& keys,Shifter& lever) const noexcept {
    held={};
    for (unsigned i=0;i<factory.size();++i) if (mask&(1u<<i)) held.set(factory[i]);
    for (unsigned i=0;i<road_keys.size();++i) if (service&(1u<<i)) held.set(road_keys[i]);
    if (mask&(1u<<22)) held.set(K::ctrl);
    if (mask&(1u<<23)) held.set(K::back);
    model::DriveState drive{};
    drive.gear=gear;
    drive.ignition_off=off;
    lever.reset(drive);
    keys=pedals;
}

HeldControls::Words HeldControls::encode() const noexcept {
    const auto& p=pedals;
    return {mask,gear|(unsigned(off)<<4),p.throttle_ticks_,p.brake_,
        p.load_|(p.launch_<<8)|(p.recent_<<16)|(p.delay_<<24),service};
}

std::optional<HeldControls> HeldControls::decode(Words words,unsigned ticks) noexcept {
    HeldControls out;
    out.service=words[5];
    out.mask=words[0]; out.gear=words[1]&15; out.off=bool(words[1]&16);
    auto& p=out.pedals;
    p.profile_=Keyboard::freight;
    p.throttle_ticks_=words[2]; p.brake_=words[3]; p.load_=words[4]&255;
    p.launch_=(words[4]>>8)&255; p.recent_=(words[4]>>16)&255; p.delay_=words[4]>>24;
    if (!ticks || !out.active() || out.service>>road_keys.size() || out.mask>>24 || words[1]>>5 || out.gear==15 ||
        p.throttle_ticks_>ticks || p.brake_>ticks || p.brake_>1000000 || (p.brake_ && p.throttle_ticks_) ||
        p.load_>16 || p.launch_>24-(10*p.load_+8)/16 || p.launch_>p.throttle_ticks_ ||
        p.recent_>14 || p.delay_>39 || (p.brake_ && !p.delay_)) return {};
    return out;
}
} // namespace reht2::session
