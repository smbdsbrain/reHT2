#include <reht2/session/menu.hpp>
#include <reht2/session/film.hpp>
#include <reht2/session/detail/record.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::session {
namespace {
constexpr unsigned magic=0x49544852; // RHTI
enum Section : unsigned { game,load,controls,video,guide,credits,quit,movies,sections };
constexpr unsigned lines[]={7,0,Bindings::count+2,9,12,4,2};
using K=Key;
using V=model::MenuView;
unsigned cycle(unsigned value,int delta,unsigned limit) {
    return delta>0 ? (value+1)%limit : (value ? value-1 : limit-1);
}
unsigned change(unsigned n,int dir,unsigned limit,unsigned step=1) {
    return dir<0 ? n-std::min(n,step) : std::min(n+step,limit);
}
bool valid(const GameSettings& s) {
    return s.slot<=79 && s.variant<=10000 && s.traffic>=1 && s.traffic<=14 &&
           s.days<=100 && s.fair<=100 && s.quality<=3 && s.display.valid();
}
}
std::vector<std::uint8_t> GameSettings::save() const {
    if (!valid(*this)) return {};
    detail::Writer w;
    w.u32(magic); w.u32(display.extended() ? 2 : 1);
    w.u32(slot); w.u32(variant); w.u32(traffic); w.u32(days); w.u32(fair); w.u32(quality);
    w.u32(unsigned(arcade)+2u*manual+4u*gog+8u*bonnet+16u*mute+32u*lite);
    for (auto k:bindings.keys_) w.u32(code(k));
    if (display.extended()) {
        w.u32(display.mode); w.u32(display.mirrors); w.u32(display.distance);
        w.u32(display.effects); w.u32(display.budget);
    }
    w.u32(detail::checksum({w.bytes.data(),w.bytes.size()}));
    return std::move(w.bytes);
}
std::optional<GameSettings> GameSettings::read(base::ByteView b) {
    if (!b.data || (b.size!=file_size && b.size!=extended_size)) return {};
    base::Reader r(b);
    if (r.u32_le()!=magic || r.u32_le()!=(b.size==file_size ? 1u : 2u)) return {};
    GameSettings s;
    s.slot=*r.u32_le(); s.variant=*r.u32_le(); s.traffic=*r.u32_le();
    s.days=*r.u32_le(); s.fair=*r.u32_le(); s.quality=*r.u32_le();
    const auto flags=*r.u32_le();
    if (flags>63 || !valid(s)) return {};
    s.arcade=flags&1; s.manual=flags&2; s.gog=flags&4;
    s.bonnet=flags&8; s.mute=flags&16; s.lite=flags&32;
    s.bindings.keys_.fill(K::none);
    for (unsigned a=0;a<Bindings::count;++a)
        if (!s.bindings.assign(static_cast<Action>(a),static_cast<K>(*r.u32_le()))) return {};
    if (b.size==extended_size) {
        auto& d=s.display;
        d.mode=*r.u32_le(); d.mirrors=*r.u32_le(); d.distance=*r.u32_le();
        d.effects=*r.u32_le(); d.budget=*r.u32_le();
        if (!d.valid()) return {};
    }
    if (r.u32_le()!=detail::checksum({b.data,b.size-4})) return {};
    return s;
}

std::vector<Choice> starters(const std::vector<model::VehicleSpec>& specs,const std::vector<model::Variant>& fleet) {
    std::vector<Choice> result;
    for (const auto& spec:specs) {
        if (spec.trailer_type_raw || spec.num_gear_raw<2 || spec.num_gear_raw>=spec.ratios.size()) continue;
        if (fleet.empty()) result.push_back({spec.slot,0,0,spec.key});
        else for (const auto& v:fleet) if (v.slot==spec.slot && model::driveable(v) && spec.body!=model::Body::none)
            result.push_back({spec.slot,v.id,v.color,spec.key});
    }
    return result;
}
Menu::Menu(GameSettings s,std::vector<Choice> choices,bool resume,bool career)
    : saved_(s),draft_(s),choices_(std::move(choices)),resume_(resume),career_(career) {
    candidate_=draft_.display.mode;
    if (!choices_.empty()) {
        for (unsigned i=0;i<choices_.size();++i) if (choices_[i].slot==s.slot) {
            vehicle_=i;
            if (!s.variant || s.variant==choices_[i].variant) break;
        }
        draft_.slot=choices_[vehicle_].slot;
        draft_.variant=choices_[vehicle_].variant;
        saved_=draft_;
    } else section_=resume ? load : controls;
}
bool Menu::enabled(unsigned s) const {
    return s<sections && (s!=movies || has_movies_) && (s!=game || !choices_.empty()) && (s!=load || resume_);
}
unsigned Menu::count() const { return section_==movies ? 3+unsigned(films_.size()) : lines[section_]; }
unsigned Menu::offset() const {
    return scroll_;
}
bool Menu::elapse(unsigned ms) noexcept {
    const auto intro=remaining_,hint=delay_,seconds=(preview_+999)/1000;
    remaining_-=std::min(remaining_,ms);
    delay_-=std::min(delay_,ms);
    if (preview_) {
        if (ms>=preview_) unavailable();
        else preview_-=ms;
    }
    return (intro && !remaining_) || (hint && !delay_) || seconds!=(preview_+999)/1000;
}
void Menu::unavailable() noexcept {
    preview_=0;
    draft_.display.mode=candidate_=model::Display::safe_mode;
    failed_=true;
    leave_pointer();
}
void Menu::select(unsigned s) {
    if (!enabled(s)) return;
    if (section_!=s) row_=scroll_=0;
    section_=s;
    inside_=capture_=conflict_=false;
}
void Menu::open(bool enter) {
    if (section_==load) {
        if (enter && resume_) launch_=Launch::resume;
    } else inside_=true;
}
void Menu::walk(int step) {
    conflict_=false;
    if (inside_) {
        do row_=cycle(row_,step,count());
        while (section_==game && !career_ && row_>=2);
        if (row_<scroll_) scroll_=row_;
        if (row_>=scroll_+V::visible) scroll_=row_+1-V::visible;
    } else {
        auto s=section_;
        do s=cycle(s,step,sections); while (!enabled(s));
        select(s);
    }
}
void Menu::activate(int dir) {
    if (!inside_) { open(!dir); return; }
    auto& p=draft_;
    if (section_==game) {
        if (!row_) {
            if (!dir && !choices_.empty()) launch_=Launch::start;
        } else if (row_==1) {
            vehicle_=cycle(vehicle_,dir<0 ? -1 : 1,static_cast<unsigned>(choices_.size()));
            p.slot=choices_[vehicle_].slot;
            p.variant=choices_[vehicle_].variant;
        } else if (career_) {
            if (row_==2) p.arcade=!p.arcade;
            if (row_==3) p.traffic=std::max(1u,change(p.traffic,dir,14));
            if (row_==4) p.fair=change(p.fair,dir,100,5);
            if (row_==5) p.days=change(p.days,dir,100,5);
            if (row_==6) p.gog=!p.gog;
        }
    } else if (section_==controls) {
        if (!row_) p.manual=!p.manual;
        else if (row_==1) { if (!dir) p.bindings=Bindings{}; }
        else if (!dir) capture_=true;
    } else if (section_==video) {
        if (!row_) p.quality=change(p.quality,dir,3);
        if (row_==1) p.bonnet=!p.bonnet;
        if (row_==2) p.mute=!p.mute;
        auto& d=p.display;
        failed_=false;
        if (row_==3) { p.lite=!p.lite; candidate_=d.mode=0; }
        if (row_==4) {
            if (dir) candidate_=cycle(candidate_,dir,5);
            else if (candidate_!=d.mode) preview_=model::Display::preview_ms;
        }
        if (row_==5) d.mirrors=cycle(d.mirrors,dir<0 ? -1 : 1,3);
        if (row_==6) d.distance=cycle(d.distance,dir<0 ? -1 : 1,4);
        if (row_==7) d.effects=cycle(d.effects,dir<0 ? -1 : 1,4);
        if (row_==8) {
            const auto& limits=model::Display::budgets;
            const auto it=std::find(limits.begin(),limits.end(),d.budget);
            const auto index=it==limits.end() ? 0u : unsigned(it-limits.begin());
            d.budget=limits[cycle(index,dir<0 ? -1 : 1,unsigned(limits.size()))];
        }
    } else if (section_==quit && !dir) {
        if (row_) launch_=Launch::quit;
        else select(!choices_.empty() ? game : controls);
    } else if (!dir) inside_=false;
}
void Menu::library(std::vector<std::string> names,bool focus) {
    has_movies_=true;
    films_=std::move(names);
    if (focus) {
        remaining_=0; select(movies); open(true);
        row_=films_.empty() ? 0u : 3u;
    }
}
void Menu::returned(std::vector<std::string> names,bool success) {
    const bool removed=launch_==Launch::remove;
    launch_=Launch::waiting;
    films_=std::move(names);
    row_=std::min(row_,count()-1);
    scroll_=std::min(scroll_,row_);
    message_=success ? (removed ? "ФИЛЬМ УДАЛЕН" : "") : "ФИЛЬМ НЕДОСТУПЕН";
    pending_.clear(); confirm_=false;
}
void Menu::text(std::string_view input) {
    if (!editing_ || input.empty()) return;
    auto next=name_+std::string(input);
    if (film_name(next) || (next.back()==' ' && film_name(next+"a"))) name_=std::move(next);
}
void Menu::film_key(Key k) {
    if (confirm_) {
        if (k==K::enter || k==K::pad_enter) launch_=Launch::remove;
        if (k==K::esc) { confirm_=false; pending_.clear(); }
        return;
    }
    if (editing_) {
        if (k==K::esc) { editing_=false; name_=previous_; }
        if (k==K::back && !name_.empty()) {
            auto pos=name_.size()-1;
            while (pos && (static_cast<unsigned char>(name_[pos])&0xc0u)==0x80u) --pos;
            name_.resize(pos);
        }
        if ((k==K::enter || k==K::pad_enter) && film_name(name_)) {
            editing_=false;
            if (previous_!=name_) armed_=false;
            row_=1;
        }
        return;
    }
    message_.clear();
    if (k==K::tab || k==K::esc) { inside_=false; return; }
    if (k==K::down || k==K::up) { walk(k==K::up ? -1 : 1); return; }
    if (k==K::del && row_>=3) {
        pending_=films_.at(row_-3); confirm_=true;
    }
    if (k!=K::enter && k!=K::pad_enter && k!=K::space) return;
    if (!row_) { previous_=name_; name_.clear(); editing_=true; }
    else if (row_==1) {
        if (armed_) armed_=false;
        else if (!film_name(name_)) message_="СНАЧАЛА ВВЕДИТЕ ИМЯ ФИЛЬМА";
        else if (std::find(films_.begin(),films_.end(),name_)!=films_.end()) message_="ИМЯ ЗАНЯТО";
        else armed_=true;
    } else if (row_==2) {
        if (films_.empty()) message_="НЕТ ЗАПИСЕЙ";
        else { pending_=films_.front(); launch_=Launch::demo; }
    } else { pending_=films_.at(row_-3); launch_=Launch::play; }
}

void Menu::key(Key k,bool repeat) {
    if (launch_!=Launch::waiting || repeat || k==K::none) return;
    leave_pointer();
    if (preview_) {
        if (k==K::enter || k==K::pad_enter) { draft_.display.mode=candidate_; preview_=0; }
        else if (k==K::esc) unavailable();
        return;
    }
    if (remaining_) { remaining_=0; return; }
    if (section_==movies && inside_) { film_key(k); return; }
    if (has_movies_ && !capture_ && k==K::f9) { select(movies); open(true); return; }
    if (capture_) {
        conflict_=k!=K::esc && !draft_.bindings.assign(static_cast<Action>(row_-2),k);
        capture_=conflict_;
        return;
    }
    if (k==K::esc) {
        if (inside_) {
            if (section_==game) {
                draft_.slot=saved_.slot; draft_.variant=saved_.variant; draft_.traffic=saved_.traffic;
                draft_.arcade=saved_.arcade; draft_.days=saved_.days; draft_.fair=saved_.fair; draft_.gog=saved_.gog;
                for (unsigned i=0;i<choices_.size();++i) if (choices_[i].slot==draft_.slot &&
                    choices_[i].variant==draft_.variant) vehicle_=i;
            } else if (section_==controls) {
                draft_.bindings=saved_.bindings; draft_.manual=saved_.manual;
            } else if (section_==video) {
                draft_.quality=saved_.quality; draft_.mute=saved_.mute; draft_.lite=saved_.lite; draft_.bonnet=saved_.bonnet;
                draft_.display=saved_.display; candidate_=saved_.display.mode; failed_=false;
            }
            row_=scroll_=0; inside_=false;
        } else { select(quit); row_=0; inside_=true; }
    } else if (k==K::tab) {
        if (inside_) inside_=false;
        else open(false);
    } else if (k==K::up || k==K::down) walk(k==K::up ? -1 : 1);
    else if (k==K::right || k==K::left) {
        if (inside_ || k==K::right) activate(k==K::left ? -1 : 1);
    } else if (k==K::enter || k==K::pad_enter || k==K::space) activate(0);
}
void Menu::wheel(int direction) {
    leave_pointer();
    if (!preview_ && direction && !editing_ && !confirm_ && !remaining_ && launch_==Launch::waiting && !capture_) walk(direction>0 ? -1 : 1);
}
void Menu::pointer(double x,double y,int w,int h,bool click,unsigned clicks) {
    const auto previous=hover_;
    const auto old_delay=delay_;
    leave_pointer();
    if (editing_ || confirm_ || w<=0 || h<=0 || launch_!=Launch::waiting || capture_ || (click && clicks!=1)) return;
    const auto hover=[&](unsigned target) {
        if (!click) {
            hover_=target;
            delay_=previous==target ? old_delay : model::Display::tip_ms;
        }
    };
    const auto scale=std::min(double(w)/V::width,double(h)/V::height);
    x=(x-w*.5)/scale+V::width*.5;
    y=(y-h*.5)/scale+V::height*.5;
    if (!(x>=0 && x<V::width && y>=0 && y<V::height)) return;
    if (remaining_) { if (click) remaining_=0; return; }
    if (preview_) {
        if (click && y>=V::first && y<V::first+2*V::row_height && x>=V::left && x<V::right &&
            (int(y)-V::first)%V::row_height<V::row_height-4)
            key(y<V::first+V::row_height ? K::enter : K::esc);
        return;
    }
    if (y<V::first) return;
    const auto local=static_cast<int>(y)-V::first;
    if (local%V::row_height>=V::row_height-4) return;
    const unsigned i=static_cast<unsigned>(local/V::row_height);
    if (x>=V::nav_left && x<V::nav_right && enabled(i)) {
        select(i);
        hover(i+1);
        if (click) open(true);
    } else if (x>=V::left && x<V::right && i<V::visible && offset()+i<count() &&
               enabled(section_) && (section_!=game || career_ || i<2)) {
        row_=offset()+i;
        inside_=true;
        if (section_!=guide && section_!=credits &&
            !(section_==movies && row_==2 && films_.empty())) hover(10000u*(section_+1)+row_);
        if (click) {
            if (section_==movies) { film_key(K::enter); return; }
            const bool adjust=(section_==game && row_>0) || section_==video;
            const int direction=adjust && x>=V::right-122 ? (x<V::right-65 ? -1 : 1) : 0;
            activate(direction);
        }
    }
}

model::MenuView Menu::screen() const {
    using std::to_string;
    V v;
    v.splash=splash();
    v.nav={{"ИГРА","",enabled(game)},{"ПРОДОЛЖИТЬ","",resume_},{"УПРАВЛЕНИЕ",""},{"ВИД И ЗВУК",""},
           {"СПРАВКА",""},{"О ПРОЕКТЕ",""},{"ВЫХОД",""}};
    if (has_movies_) v.nav.push_back({"ВИДЕОПЛЕЕР  F9",""});
    v.heading=v.nav[section_].name;
    v.section=section_; v.cursor=row_; v.offset=offset(); v.inside=inside_; v.capture=capture_;
    v.hint="СТРЕЛКИ ВЫБОР   ENTER ПРИНЯТЬ   TAB К РАЗДЕЛАМ   ESC ОТМЕНА";
    v.foot=career_ ? "КАРЬЕРА" : "СВОБОДНАЯ ПОЕЗДКА";
    if (armed_) { v.foot="REC  "+name_; v.recording=true; }
    const auto& p=draft_;
    if (section_==movies) {
        v.rows={{"ИМЯ ФИЛЬМА",editing_ ? name_+"_" : name_},{"ЗАПИСЬ",armed_ ? "ВКЛ" : "ВЫКЛ"},
                {"ДЕМОНСТРАЦИЯ","",!films_.empty()}};
        for (const auto& name:films_) v.rows.push_back({name,"ПРОСМОТР"});
        v.hint=confirm_ ? "УДАЛИТЬ ФИЛЬМ   ENTER ДА   ESC НЕТ" :
               editing_ ? "ВВЕДИТЕ ИМЯ   ENTER ПРИНЯТЬ   ESC ОТМЕНА" :
               !message_.empty() ? message_ : "ENTER ВЫБРАТЬ   DEL УДАЛИТЬ   TAB К РАЗДЕЛАМ";
        v.capture=editing_ || confirm_;
    } else if (section_==game && !choices_.empty()) {
        const auto& car=choices_[vehicle_];
        v.rows={{career_ ? "НАЧАТЬ КАРЬЕРУ" : "НАЧАТЬ ПОЕЗДКУ",">"},{"МАШИНА",car.name.substr(0,15)+" / "+to_string(car.paint)},
                {"СЛОЖНОСТЬ",p.arcade ? "АРКАДА" : "СИМУЛЯТОР",career_},
                {"ТРАФИК",to_string(p.traffic)+" / 14",career_},
                {"ЯСНАЯ ПОГОДА",to_string(p.fair)+" %",career_},{"ДЛИНА ДНЯ",to_string(p.days)+" %",career_},
                {"РАСКЛАДКА",p.gog ? "GOG" : "STEAM",career_}};
        if (row_==1) v.hint="TECH "+to_string(car.slot)+"   ВАРИАНТ "+to_string(car.variant)+"   ЦВЕТ "+to_string(car.paint);
        if (row_==2 && career_) v.hint=p.arcade ? "ЗАПРАВКА И РЕМОНТ ПРИ ВЪЕЗДЕ" : "ОСТАНОВИТЕСЬ И ВЫБЕРИТЕ УСЛУГИ НА АЗС И СТО";
    } else if (section_==load) v.hint="ENTER ВОССТАНОВИТЬ ПОЕЗДКУ ПО ЖУРНАЛУ";
    else if (section_==controls) {
        v.rows={{"КОРОБКА ПЕРЕДАЧ",p.manual ? "РУЧНАЯ" : "АВТОМАТ"},{"СБРОСИТЬ КЛАВИШИ",""}};
        for (unsigned j=0;j<Bindings::count;++j) {
            const auto a=static_cast<Action>(j);
            v.rows.push_back({action_name(a),key_name(p.bindings.get(a))});
        }
        if (capture_) v.hint=conflict_ ? "КЛАВИША ЗАНЯТА ИЛИ НЕДОСТУПНА   ESC ОТМЕНА" : "НАЖМИТЕ НОВУЮ КЛАВИШУ   ESC ОТМЕНА";
        else if (row_==2+index(Action::first) && !p.gog) v.hint="ПРЯМОЙ ВЫБОР ПЕРВОЙ ПЕРЕДАЧИ В РАСКЛАДКЕ GOG";
    } else if (section_==video) {
        v.rows={{"УРОВЕНЬ ДЕТАЛИЗАЦИИ",to_string(p.quality)},{"КАМЕРА",p.bonnet ? "КАБИНА" : "СНАРУЖИ"},
                {"ЗВУК",p.mute ? "ВЫКЛ" : "ВКЛ"},{"ШИРОКИЙ ЭКРАН",p.lite ? "640 X 360" : "1280 X 720"}};
        auto d=p.display;
        d.mode=candidate_;
        auto sz=d.size(p.lite);
        const char* mirrors[]={"ВЫКЛ","ЦЕНТР","БОКОВЫЕ"};
        const char* effects[]={"ВЫКЛ","СЛЕДЫ","БЛИКИ","ВСЕ"};
        v.rows.push_back({"ПРОБА РЕЖИМА",to_string(sz.width)+" X "+to_string(sz.height)});
        v.rows.push_back({"ЗЕРКАЛА",mirrors[d.mirrors]});
        v.rows.push_back({"ВИДИМОСТЬ",to_string(unsigned(d.range()))+" М"});
        v.rows.push_back({"ЭФФЕКТЫ",effects[d.effects]});
        v.rows.push_back({"ПАМЯТЬ ТЕКСТУР",d.budget ? to_string(d.budget)+" МИБ" : "АВТО"});
        if (row_==4) v.hint="СТРЕЛКИ ВЫБОР   ENTER ПРОБА   ESC ОТМЕНА";
        if (failed_) v.hint="УСТАНОВЛЕН РЕЗЕРВНЫЙ РЕЖИМ 1024 X 768";
        if (preview_) {
            v.heading="СОХРАНИТЬ РЕЖИМ";
            v.rows={{"СОХРАНИТЬ",to_string(sz.width)+" X "+to_string(sz.height)},{"ВЕРНУТЬ","1024 X 768"}};
            v.offset=v.cursor=0;
            v.capture=true;
            v.hint="ENTER ДА   ESC НЕТ   ВОЗВРАТ ЧЕРЕЗ "+to_string((preview_+999)/1000)+" С";
        }
    } else if (section_==guide) {
        for (auto& line:p.bindings.help(p.manual,p.gog,career_)) v.rows.push_back({line,""});
        v.hint="КОЛЕСО ИЛИ СТРЕЛКИ ДЛЯ ПРОКРУТКИ   ESC НАЗАД";
    } else if (section_==credits) {
        v.rows={{"REHT2 / О ПРОЕКТЕ",""},{"ДВИЖОК   КОМАНДА REHT2",""},
                {"ДАННЫЕ   ИЗ УСТАНОВКИ ИГРОКА",""},{"ГРАФИКА   OPENGL ES 2.0",""}};
    } else if (section_==quit) v.rows={{"ВЕРНУТЬСЯ В МЕНЮ",""},{"ЗАВЕРШИТЬ ИГРУ",""}};
    if (english_) {
        const char* tabs[]={"GAME","CONTINUE","CONTROLS","DISPLAY AND AUDIO","HELP","CREDITS","EXIT","FILMS  F9"};
        for (unsigned i=0;i<v.nav.size();++i) v.nav[i].name=tabs[i];
        v.heading=tabs[section_];
        v.hint="ARROWS SELECT   ENTER ACCEPT   TAB SECTIONS   ESC CANCEL";
        if (!armed_) v.foot=career_ ? "CAREER" : "FREE DRIVE";
        const auto label=[&](std::initializer_list<const char*> names) {
            unsigned i=0;
            for (auto s:names) { if (i>=v.rows.size()) break; v.rows[i++].name=s; }
        };
        auto yes=[](bool set){ return set ? "ON" : "OFF"; };
        if (section_==game && !v.rows.empty()) {
            label({"START","VEHICLE","DIFFICULTY","TRAFFIC","CLEAR SKY","DAY LENGTH","KEY LAYOUT"});
            v.rows[2].value=p.arcade ? "ARCADE" : "SIMULATION";
            if (row_==1) v.hint="TECH "+to_string(p.slot)+"   VARIANT "+to_string(p.variant);
        } else if (section_==load) v.hint="ENTER TO RESUME YOUR TRIP";
        else if (section_==controls) {
            label({"TRANSMISSION","RESET KEYS"});
            v.rows[0].value=p.manual ? "MANUAL" : "AUTOMATIC";
            if (capture_) v.hint=conflict_ ? "KEY IN USE OR UNAVAILABLE   ESC CANCEL" : "PRESS NEW KEY   ESC CANCEL";
        } else if (section_==video) {
            if (preview_) {
                v.heading="KEEP THIS MODE";
                label({"KEEP","RESTORE"});
                v.hint="ENTER KEEP   ESC RESTORE   RESET IN "+to_string((preview_+999)/1000)+" S";
            } else {
                label({"TEXTURE SET","CAMERA","SOUND","WIDESCREEN","TEST RESOLUTION","MIRRORS","VIEW RANGE","EFFECTS","TEXTURE BUDGET"});
                v.rows[1].value=p.bonnet ? "CAB" : "EXTERIOR";
                v.rows[2].value=yes(!p.mute);
                const char* mirrors[]={"OFF","CENTRE","SIDES"};
                const char* effects[]={"OFF","TRACKS","GLOSS","ALL"};
                const auto& d=p.display;
                v.rows[5].value=mirrors[d.mirrors];
                v.rows[6].value=to_string(unsigned(d.range()))+" M";
                v.rows[7].value=effects[d.effects];
                v.rows[8].value=d.budget ? to_string(d.budget)+" MIB" : "AUTO";
                if (row_==4) v.hint="ARROWS SELECT   ENTER TEST   ESC CANCEL";
                if (failed_) v.hint="FALLBACK TO 1024 X 768";
            }
        } else if (section_==movies) {
            label({"MOVIE NAME","RECORDING","DEMO"});
            v.rows[1].value=yes(armed_);
            for (unsigned i=3;i<v.rows.size();++i) v.rows[i].value="PLAY";
            v.hint=confirm_ ? "DELETE FILM   ENTER YES   ESC NO" :
                   editing_ ? "ENTER NAME   ENTER ACCEPT   ESC CANCEL" :
                   !message_.empty() ? "CHECK NAME OR FILE" : "ENTER SELECT   DEL DELETE   TAB SECTIONS";
        } else if (section_==credits) label({"ABOUT REHT2","ENGINE   REHT2 TEAM","DATA   LOCAL INSTALLATION","GRAPHICS   OPENGL ES 2.0"});
        else if (section_==quit) label({"BACK TO MENU","QUIT"});
        else if (section_==guide) v.hint="WHEEL OR ARROWS TO SCROLL   ESC BACK";
    }
    if (tip_visible()) {
        const bool en=english_;
        if (hover_<10000) {
            const char* ru[]={"ВЫБРАТЬ МАШИНУ И НАЧАТЬ ПОЕЗДКУ","ВЕРНУТЬСЯ В СОХРАНЕННЫЙ РЕЙС","ИЗМЕНИТЬ КЛАВИШИ И КОРОБКУ ПЕРЕДАЧ",
                "НАСТРОИТЬ ЭКРАН И ЗВУК","ПОКАЗАТЬ ДЕЙСТВУЮЩИЕ КЛАВИШИ","СВЕДЕНИЯ О ПРОЕКТЕ","ПЕРЕЙТИ К ПОДТВЕРЖДЕНИЮ ВЫХОДА","ЗАПИСАТЬ ИЛИ ПОКАЗАТЬ ПОЕЗДКУ"};
            const char* us[]={"CHOOSE A VEHICLE AND START","RESUME SAVED TRIP","CHANGE KEYS AND TRANSMISSION",
                "SET DISPLAY AND AUDIO","SHOW CURRENT KEYS","ABOUT THIS PROJECT","OPEN EXIT CONFIRMATION","RECORD OR PLAY A DRIVE"};
            v.hint=en ? us[section_] : ru[section_];
        } else if (section_==video) {
            const char* ru[]={"ВЫБРАТЬ НАБОР ТЕКСТУР RES","НАЧАТЬ В КАБИНЕ ИЛИ ЗА МАШИНОЙ","ВКЛЮЧИТЬ ИЛИ ВЫКЛЮЧИТЬ ЗВУК",
                "ПЕРЕЙТИ НА ЭКРАН 16 К 9","ВЫБРАТЬ РАЗМЕР СТРЕЛКАМИ И НАЖАТЬ ENTER ДЛЯ ПРОБЫ",
                "ВЫБРАТЬ ЦЕНТРАЛЬНОЕ ИЛИ ДВА БОКОВЫХ ЗЕРКАЛА","ИЗМЕНИТЬ ДАЛЬНОСТЬ ВИДИМОСТИ В МЕТРАХ",
                "СЛЕДЫ И ЧАСТИЦЫ   БЛИКИ НА ВОДЕ И КУЗОВЕ","ОГРАНИЧИТЬ ОБЪЕМ ЗАГРУЖЕННЫХ ТЕКСТУР"};
            const char* us[]={"CHOOSE RES TEXTURE SET","START IN CAB OR BEHIND THE VEHICLE","TURN SOUND ON OR OFF","SWITCH TO A WIDESCREEN SIZE",
                "CHOOSE RESOLUTION WITH ARROWS AND PRESS ENTER TO TEST","SELECT REAR OR SIDE MIRRORS","SET VIEW DISTANCE IN METRES",
                "TYRE MARKS AND PARTICLES   WATER AND BODY GLOSS","LIMIT LOADED TEXTURE BYTES"};
            v.hint=en ? us[row_] : ru[row_];
        } else if (section_==controls && row_>=2)
            v.hint=(en ? "REASSIGN KEY FOR " : "ИЗМЕНИТЬ КЛАВИШУ ДЕЙСТВИЯ ")+v.rows[row_].name;
        else if (section_==movies && row_>=3)
            v.hint=(en ? "PLAY FILM " : "ВОСПРОИЗВЕСТИ ФИЛЬМ ")+v.rows[row_].name;
        else if (row_<v.rows.size()) v.hint=(en ? "ENTER   " : "ВЫБРАТЬ   ")+v.rows[row_].name;
    }
    return v;
}
} // namespace reht2::session
