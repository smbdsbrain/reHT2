#include "projector.hpp"
#include "delivery_io.hpp"
#include <reht2/assets/variants.hpp>
#include <reht2/adapters/output.hpp>
#include <charconv>
#include <reht2/assets/font.hpp>
#include <reht2/formats/ini.hpp>
#include <algorithm>
#include <iostream>
#include <iomanip>
#include <stdexcept>

namespace trip {
using namespace reht2;
using K=session::Key;

namespace {
unsigned menu_number(std::string_view text) {
    unsigned ms=0;
    const auto r=std::from_chars(text.data(),text.data()+text.size(),ms);
    if (r.ec!=std::errc{} || r.ptr!=text.data()+text.size()) throw std::invalid_argument("invalid menu number");
    return ms;
}
void menu_fonts(Options& opts,const ports::IReadStore& source) {
    if (opts.contract() || opts.font) return;
    if (!opts.fonts && (opts.lite || opts.headless)) return;
    bool ru=true;
    ports::ByteBuffer data;
    auto ini=source.open("TRUCK.INI");
    if (ini && ports::read_all(*ini,formats::ini_limit,data)==ports::IoError::none) {
        auto cfg=formats::parse_ini("TRUCK.INI",{data.data(),data.size()});
        if (auto* values=std::get_if<formats::Ini>(&cfg)) ru=(*values)["env"]["langv"].text!="eng";
    }
    for (auto path:{"MENU.FON","LARGE.FON","menublk.fon","matrix.fon","matrix1.fon","matrix2.fon","icon.fon"}) {
        auto src=source.open(path);
        if (!src || ports::read_all(*src,formats::font_limit,data)!=ports::IoError::none) {
            if (opts.fonts) throw std::invalid_argument("font unavailable");
            continue;
        }
        auto face=assets::font({data.data(),data.size()},ru);
        if (!face) {
            if (opts.fonts) throw std::invalid_argument("invalid FON");
            continue;
        }
        if (opts.visual_report) {
            unsigned active=0,ink=0,advances=0;
            for (auto mask:face->ink) {
                if (mask) ++active;
                while (mask) { mask&=mask-1; ++ink; }
            }
            for (unsigned j=0;j<256;++j) advances+=(j+1)*face->advance[j]+face->start[j];
            opts.metrics.push_back({face->width,face->height,active,ink,advances,face->measure("0123456789")});
        }
        if (std::string_view(path)=="MENU.FON" && face->width<=8 && face->height<=12)
            opts.font=std::move(*face);
        if (!opts.visual_report && !opts.fonts) break;
    }
}
}

bool startup(Options& opts,const assets::Catalog& catalog,const ports::IReadStore& source) {
    auto& p=opts.settings;
    auto& job=opts.freight;
    namespace fs=std::filesystem;
    p.slot=opts.vehicle.value_or(21);
    p.variant=job.variant.value_or(0);
    p.traffic=job.density ? job.density : 4;
    p.quality=opts.quality;
    p.bonnet=opts.bonnet; p.mute=opts.mute; p.lite=opts.lite;
    p.arcade=job.stations==sim::ShopMode::arcade;
    p.days=opts.weather.days.value_or(50); p.fair=opts.weather.fair.value_or(60);
    if (!opts.keyboard.empty()) {
        if (!opts.ticks || job.pilot || !opts.to.empty() || !job.bays.empty())
            throw std::invalid_argument("physical key playback needs --ticks and no pilot");
        opts.world=true;
        if (job.gate) job.free=true;
    }
    if (opts.menu) {
        opts.world=true;
        if ((job.requested && !job.gate) || !opts.weather.load.empty() || job.driver || !job.load.empty())
            throw std::invalid_argument("menu requires free driving or a new career / career journal");
        if (!opts.preferences.empty() && fs::exists(opts.preferences)) {
            const auto v=adapters::read_file(opts.preferences,session::GameSettings::extended_size);
            auto saved=session::GameSettings::read({v.data(),v.size()});
            if (!saved) throw std::invalid_argument("invalid RHTI preferences");
            p=*saved;
        }
        if (job.gate) {
            if (job.fleet.empty() || job.supply.empty() || job.goods.empty())
                throw std::invalid_argument("career menu needs --tables DIR and --supply FILE");
            const auto bytes=adapters::read_file(job.fleet,formats::variants_limit);
            opts.menu_fleet=checked(assets::load_variants(job.fleet.u8string(),{bytes.data(),bytes.size()},catalog));
            opts.menu_key=delivery_io::table_key(bytes);
        }
        const auto resume=job.resume.empty() ? job.checkpoint : job.resume;
        bool available=false;
        if (job.gate && !resume.empty() && fs::is_regular_file(resume)) {
            const auto bytes=adapters::read_file(resume,session::CareerTape::limit);
            available=session::valid_career_tape({bytes.data(),bytes.size()});
        }
        auto choices=session::starters(catalog.vehicles,opts.menu_fleet);
        if (choices.empty()) throw std::invalid_argument("no playable vehicles");
        const auto count=choices.size();
        unsigned models=1;
        for (std::size_t i=1;i<count;++i) if (choices[i].slot!=choices[i-1].slot) ++models;
        menu_fonts(opts,source);
        session::Menu menu(p,std::move(choices),available,job.gate!=0);
        menu.language(opts.font && !opts.font->cyrillic);
        const bool library=!opts.contract() && (opts.film_menu || (!opts.headless && opts.menu_input.empty()));
        if (library) menu.library(movies(opts));
        std::string_view events=opts.menu_input;
        const auto service=[&]{
            const auto action=menu.launch();
            if (action!=session::Launch::play && action!=session::Launch::demo && action!=session::Launch::remove)
                return;
            opts.playing=menu.pending();
            opts.demo=action==session::Launch::demo;
            if (action!=session::Launch::remove && (opts.headless || opts.test)) return;
            bool ok=false;
            try {
                ok=action==session::Launch::remove ? erase_film(opts,catalog,source) : project(opts,catalog,source)==0;
            } catch (const std::exception&) {
                ok=false;
            } catch (const base::Diagnostic&) { ok=false; }
            opts.playing.clear(); opts.demo=false;
            menu.returned(movies(opts),ok);
        };
        while (!events.empty()) {
            const auto sep=events.find(',');
            const auto token=events.substr(0,sep);
            if (menu.launch()!=session::Launch::waiting) throw std::invalid_argument("input after leaving menu");
            if (token=="WAIT") menu.elapse(1100);
            else if (token.substr(0,5)=="WAIT=") menu.elapse(menu_number(token.substr(5)));
            else if (token=="LEAVE") menu.leave_pointer();
            else if (token=="UNAVAILABLE" && menu.preview()) menu.unavailable();
            else if (token.substr(0,6)=="HOVER=" || token.substr(0,6)=="CLICK=") {
                const auto point=token.substr(6);
                auto j=point.find(':');
                if (j==point.npos) throw std::invalid_argument("expected menu coordinates");
                menu.pointer(menu_number(point.substr(0,j)),menu_number(point.substr(j+1)),960,540,token.front()=='C');
            }
            else if (token.substr(0,5)=="TEXT=" && menu.editing()) menu.text(token.substr(5));
            else {
                const auto k=session::parse_key(token);
                if (!k) throw std::invalid_argument("unexpected menu input");
                menu.key(*k);
            }
            service();
            if (sep==events.npos) break;
            events.remove_prefix(sep+1);
            if (events.empty()) throw std::invalid_argument("empty menu key");
        }
#ifdef REHT2_GLES2
        while (!opts.headless && menu.launch()==session::Launch::waiting) {
            menu_window(menu,opts);
            service();
            if (opts.test) break;
        }
#endif
        p=menu.result();
        if (!opts.playing.empty()) return true;
        if (menu.launch()==session::Launch::waiting || menu.launch()==session::Launch::quit) {
            model::Scene scene;
            const auto view=menu.screen();
            const auto frame=presentation::menu_frame(scene,view,16.f/9,opts.font ? &*opts.font : nullptr);
            if (!presentation::validate(scene,frame.frame)) throw std::runtime_error("invalid menu geometry");
            std::cout << "{\"menu\":" << std::quoted(menu.launch()==session::Launch::quit ? "quit" :
                          view.splash ? "intro" : "waiting") << ",\"section\":" << view.section
                      << ",\"row\":" << view.cursor << ",\"continue\":" << int(available)
                      << ",\"capture\":" << int(view.capture) << ",\"manual\":" << int(p.manual)
                      << ",\"slot\":" << p.slot << ",\"variant\":" << p.variant
                      << ",\"models\":" << models << ",\"choices\":" << count
                      << (library ? std::string(",\"armed\":")+std::to_string(int(!menu.recording().empty())) : "");
            if (opts.visual_report) {
                const auto& d=p.display;
                auto actual=d; actual.mode=menu.live_mode();
                auto size=actual.size(p.lite);
                std::cout << ",\"display\":{\"mode\":" << d.mode << ",\"size\":[" << size.width << ',' << size.height
                          << "],\"preview\":" << menu.preview() << ",\"selected\":" << menu.selected_mode()
                          << ",\"tip\":" << int(menu.tip_visible()) << ",\"hint\":" << std::quoted(view.hint)
                          << ",\"mirrors\":" << d.mirrors << ",\"range\":" << d.range()
                          << ",\"effects\":" << d.effects << ",\"mib\":" << d.budget << ",\"fonts\":[";
                bool first=true;
                for (auto row:opts.metrics) {
                    std::cout << (first ? "[" : ",[") << row[0];
                    first=false;
                    for (unsigned j=1;j<row.size();++j) std::cout << ',' << row[j];
                    std::cout << ']';
                }
                std::cout << "]}";
            }
            std::cout << ",\"triangles\":" << presentation::costs(scene,frame.frame).triangles << "}\n";
            return false;
        }
        if (opts.contract() && !menu.recording().empty()) throw std::invalid_argument("film recording unavailable for packaged contracts");
        if (!menu.recording().empty()) opts.recording=menu.recording();
        const bool loading=menu.launch()==session::Launch::resume;
        job.resume=loading ? resume : fs::path{};
        if (job.gate) {
            if (loading) { job.variant.reset(); job.opening=40000000000ull; }
            else job.variant=p.variant;
            job.density=p.traffic;
            job.stations=p.arcade ? sim::ShopMode::arcade : sim::ShopMode::manual;
            opts.weather.enabled=true;
            opts.weather.days=p.days; opts.weather.fair=p.fair;
        }
        opts.vehicle=p.slot;
        opts.quality=p.quality; opts.lite=p.lite; opts.mute=p.mute || opts.mute; opts.bonnet=p.bonnet;
        if ((opts.headless || opts.test) && !opts.ticks)
            throw std::invalid_argument("scripted menu start requires --ticks");
    }
    for (const auto& pair:opts.keyboard)
        if (!session::Keys::parse(pair.second,p.bindings)) throw std::invalid_argument("unknown physical key");
    return true;
}

session::HeldControls Run::saved_keys() const {
    return continued_keys || !options.keyboard.empty() ? session::HeldControls::capture(held,arrows,shifter) :
                                                        session::HeldControls{};
}
void Run::reset_keys() {
    continued_keys=false;
    held={}; next_keys=0;
    auto state=session.state().drive;
    if (restored && world && world->archive && !world->archive->runs().empty()) {
        const auto& pedals=world->archive->runs().back().input.pedals;
        if (pedals.manual) state.target=pedals.manual;
        else if (pedals.selector==model::Selector::reverse) state.gear=0;
        state.ignition_off=pedals.ignition_off;
    }
    if (restored && tape && !tape->runs().empty()) {
        const auto& pedals=tape->runs().back().input.pedals;
        if (pedals.manual) state.target=pedals.manual;
        else if (pedals.selector==model::Selector::reverse) state.gear=0;
        state.ignition_off=pedals.ignition_off;
    }
    shifter.reset(state);
    arrows=world && world->job ? session::KeyPedals::for_load(session.vehicle(),world->job->order().kilograms,
                                                             session::Keyboard::freight) : session::KeyPedals{};
    if (restored && options.replay && !options.freight.pilot) {
        const auto* controls=tape ? &tape->controls() : world && world->archive ? &world->archive->controls() : nullptr;
        if (controls && controls->active()) {
            if (controls->gear>session.vehicle().num_gear_raw) throw std::invalid_argument("invalid journal gear");
            controls->apply(held,arrows,shifter);
            continued_keys=true;
        }
    }
}
bool Run::cab_key(K k,bool ctrl) {
    auto& p=options.settings;
    if (k==K::t && world && world->career && !world->job->finished()) {
        business({0,"hitch"});
        arrows.change_load(session.vehicle(),world->job->state().cargo);
    }
    else if (k==K::b) player.press(session::CabKey::parking);
    else if (k==K::home || k==K::end) player.orbit(0,0,(k==K::home)==p.gog ? -.12 : .12);
    else if (k==K::v) cabin=!cabin;
    else if (sky && k==K::w) device_key(sim::SkyAction::wiper);
    else if (sky && k==K::l) device_key(ctrl ? sim::SkyAction::high : sim::SkyAction::low);
    else if (k==K::tab && world) {
        world->map.tab();
        world->enter(world->history.back());
    } else if (k==K::space || k==K::a || k==K::z || k==K::x || k==K::s) {
        const auto* use=world && world->job && world->job->vehicle_use() ? &*world->job->vehicle_use() : nullptr;
        shifter.press(k,p.manual,p.gog,session.vehicle(),session.state().drive.speed_m_s,
                      !use || (!use->empty() && use->engine()>0));
    } else return false;
    return true;
}

model::TripInput Run::scripted() {
    if (world && world->career) career_controls();
    const auto tick=session.state().drive.tick+1+(world ? world->past_ticks : 0);
    while (next_keys<options.keyboard.size() && options.keyboard[next_keys].first<tick) ++next_keys;
    if (next_keys<options.keyboard.size() && options.keyboard[next_keys].first==tick) {
        const auto keys=*session::Keys::parse(options.keyboard[next_keys++].second,options.settings.bindings);
        for (unsigned i=1;i<keys.held.size();++i) if (keys.held[i] && !held.held[i]) {
            const auto k=static_cast<K>(i);
            if (cab_key(k,keys[K::ctrl]) || !world || !world->job) continue;
            if (const auto cmd=world->desk.shortcut(*world->job,k)) {
                world->press(session,*cmd);
                world->overturned=session.state().tip.tipped();
                continue;
            }
            if (k==K::enter || k==K::plus) {
                if (world->career && world->job->empty_run()) {
                    business({0,"load"});
                    arrows=session::KeyPedals::for_load(session.vehicle(),world->job->order().kilograms,session::Keyboard::freight);
                } else world->action=model::DepotAction::load;
            } else if (k==K::back || k==K::minus) world->action=model::DepotAction::drop;
        }
        held=keys;
    }
    player.look(held[K::del],held[K::page_down]);
    return shifter.couple(shifter.pedals(arrows,held,session.state().drive.speed_m_s),options.settings.manual);
}
} // namespace trip
