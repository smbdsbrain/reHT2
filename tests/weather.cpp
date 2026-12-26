#include "firm_stand.hpp"
#include "store.hpp"
#include "weather.hpp"
#include <reht2/assets/sound.hpp>
#include <reht2/assets/weather.hpp>
#include <reht2/formats/ini.hpp>
#include <reht2/formats/wave.hpp>
#include <reht2/presentation/truck.hpp>
#include <reht2/presentation/mixer.hpp>
#include <reht2/session/weather_save.hpp>
#include <reht2/session/hud.hpp>
#include <reht2/sim/wheels.hpp>
#include <sstream>

namespace {
using namespace firm_stand;
using namespace reht2::presentation;
using A=SkyAction;

bool near(double a,double b) { return std::abs(a-b)<1.e-6; }
Climate data(unsigned second=36000,unsigned fair=0,unsigned zone=1,unsigned days=50) {
    Climate d;
    d.settings={second,days,fair,468000,zone};
    d.key=234;
    for (unsigned i=0;i<8;++i) {
        auto& z=d.zones.at(i);
        z.rain=z.sun=z.thunder=i!=4 && i!=5;
        for (unsigned c=0;c<2;++c) {
            for (unsigned h=0;h<4;++h) {
                auto& color=z.color[c][h];
                color.sky={i*.1,c*.5,h*.25};
                color.sun={1,1,1};
                color.environment={.25,.25,.25};
            }
            z.range[c]={SkyRange{10.,200.,.5},SkyRange{20.,400.,1.}};
        }
    }
    return d;
}
Weather sky(unsigned second=36000,unsigned fair=0,unsigned zone=1,unsigned days=50) {
    return Weather::create(data(second,fair,zone,days)).value();
}
void advance(Weather& w,unsigned n,double speed=0) { while (n--) w.step(speed); }

bool config(Name n) {
    std::string ini="[EffeCTs]\r\n;ignore\r\n Days = 5 ;test\r\n days=90\n#note\n";
    if (n=="nul") ini.push_back(0);
    if (n=="empty") ini="";
    if (n=="long") ini+=std::string(2049,'a');
    if (n=="size") ini=std::string(formats::ini_limit+1,'a');
    if (n=="outside") ini="a=9";
    if (n=="bracket") ini+="[bad";
    if (n=="header") ini+="[ ]";
    if (n=="key") ini+="=1";
    if (n=="equals") ini+="flag";
    if (n=="sections") for (unsigned i=0;i<260;++i) ini+="["+std::to_string(i)+"]\n";
    if (n=="fields") for (unsigned i=0;i<4097;++i) ini+="a=1\n";
    const auto parsed=formats::parse_ini("ini",{reinterpret_cast<const std::uint8_t*>(ini.data()),ini.size()});
    if (n=="first") return std::get<formats::Ini>(parsed).at("effects").at("days").text=="5";
    return std::holds_alternative<base::Diagnostic>(parsed);
}

bool files(Name n) {
    std::string ini;
    for (unsigned i=1;i<=(n=="missing" ? 7u : 8u);++i)
        ini+="[Weather"+std::to_string(i)+"]\nSunSky_GoodDay=32  128 255\n";
    ini+="Rain=off\n";
    std::string options="[Effects]\n";
    if (n=="channel") ini+="moon_badnight=1 2 256";
    if (n=="short") ini+="moon_badnight=1 2";
    if (n=="extra") ini+="moon_badnight=1 2 3 4";
    if (n=="switch") ini+="Sun=maybe";
    if (n=="fog") ini+="FogN_BadDay=300";
    if (n=="plane") ini+="FrPl_BadDay=0";
    if (n=="finite") ini+="FogN_GoodNight=nan";
    if (n=="start") options+="timestart=24";
    if (n=="period") options+="wtemp=0";
    if (n=="days") options+="days=101";
    if (n=="fair") options+="weats=-1";
    if (n=="partial") options+="weats=30x";
    fixture::Store::Files f{{"Weather.INI",{ini.begin(),ini.end()}},{"TRUCK.ini",{options.begin(),options.end()}}};
    if (n=="absent") f.erase("Weather.INI");
    if (n=="no_options") f.erase("TRUCK.ini");
    auto result=assets::load_climate(fixture::Store(std::move(f)));
    const auto* d=std::get_if<Climate>(&result);
    if (n=="start") return d && !d->settings.start_seconds;
    if (n=="defaults") return d && d->settings.fair==60 && d->settings.days==50 && d->settings.period_ms==360000;
    if (n=="palette") return d && d->zones[0].rain && !d->zones[7].rain &&
        near(d->zones[6].color[0][2].sky[1],128./255.) && d->zones[0].range[1][1].far_m==250;
    return !d;
}

bool calendar(Name n) {
    auto w=sky(0,100,0);
    if (n=="short") return sky(0,0,1,0).state().day_ticks()==8640;
    if (n=="long") return sky(0,0,1,100).state().day_ticks()==224640;
    if (n=="normal") return w.state().day_ticks()==116640;
    if (n=="hour") { advance(w,4860); return w.frame().second==3600 && !w.frame().day; }
    if (n=="before") return Weather::create(data(0),116639)->frame().second==86399;
    if (n=="dates") return Weather::create(data(0),116640ull*7123)->frame().day==7123;
    if (n=="night") return w.frame().night && w.frame().traffic_lights && w.frame().zone==4;
    if (n=="dawn") return near(sky(21600).frame().color.sky[2],.25);
    if (n=="sunset") return near(sky(79200).frame().color.sky[2],.75);
    if (n=="day") return near(sky(50400).frame().color.sky[2],.5);
    if (n=="noon") return !sky(50400,100).frame().traffic_lights;
    if (n=="clear") return !w.frame().overcast && !w.frame().rain;
    if (n=="bad") return sky().frame().color.sky[1]==.5;
    if (n=="mix") { auto t=sky(7200+2160,100,0); return near(t.frame().color.sky[0],.15); }
    if (n=="zone") return Weather::create(data(36000,100,0),116640)->frame().zone==2;
    if (n=="fog") return sky(7200).frame().fog.far_m==200 && sky(50400).frame().fog.far_m==400;
    if (n=="plane") return near(sky(28800).frame().fog.plane,.75);
    if (n=="limit") return !Weather::create(data(),1000000000000ull);
    if (n=="clock") { advance(w,4893); auto s=w.frame().second;
        return w.command({A::days,0}) && w.frame().second==s && w.state().tick==4893; }
    if (n=="midnight") { auto t=sky(86399,0,5,0); t.step(0); return t.frame().day==1 &&
        t.frame().second==9 && t.frame().shelter && !t.frame().rain; }
    if (n=="wave") { auto d=data(0,50); d.settings.period_ms=3600;
        auto t=Weather::create(d).value(); double minimum=1,maximum=0;
        for (unsigned i=0;i<432;++i) { t.step(0); minimum=std::min(minimum,t.frame().rain);
            maximum=std::max(maximum,t.frame().rain); }
        return !minimum && maximum>.99; }
    if (n=="rate") { auto d=data(0,0); d.settings.period_ms=3600; unsigned prior=433;
        for (unsigned i:{0u,25u,50u,75u,100u}) { d.settings.fair=i; auto t=Weather::create(d).value();
            unsigned rainy=0; for (unsigned j=0;j<432;++j) { t.step(0); rainy+=t.frame().rain>0; }
            if (rainy>prior) return false;
            prior=rainy;
        } return prior==0; }
    return false;
}

bool storm(Name n) {
    auto w=sky();
    if (n=="wind") return near(w.frame().wind,.35);
    if (n=="drift") { advance(w,288); return near(w.frame().cloud_scroll,.01) && w.frame().wind!=.35; }
    if (n=="soak") { advance(w,599); return w.frame().wet<1 && near(w.frame().wet,599./600.); }
    if (n=="puddle") { advance(w,600); return w.frame().wet==1 && near(w.frame().reflection,1); }
    if (n=="dry" || n=="residual") { advance(w,610); CHECK(w.command({A::fair,100}));
        if (n=="residual") return !w.frame().rain && w.frame().wet==1;
        advance(w,3599); CHECK(w.frame().wet>0); w.step(0); return !w.frame().wet; }
    if (n=="fast") { auto slow=w; advance(w,50,-40); advance(slow,50); return w.frame().glass>slow.frame().glass; }
    if (n=="finite") { w.step(NAN); return !w.frame().tick; }
    if (n=="screen") { advance(w,600); CHECK(w.command({A::fair,100})); advance(w,4200); return !w.frame().glass; }
    if (n=="flash") { advance(w,120); return w.frame().flash && w.frame().color.environment[0]==.9; }
    if (n=="automatic") { advance(w,179); CHECK(!w.frame().thunder); w.step(0); return w.frame().thunder; }
    if (n=="clear") return !sky(0,100).command({A::lightning,100});
    if (n=="roof") return !sky(0,0,5).command({A::lightning,100});
    if (n=="far") return !w.command({A::lightning,1701});
    if (n=="near") { CHECK(w.command({A::lightning,0})); w.step(0); return w.frame().thunder; }
    CHECK(w.command({A::lightning,340}));
    if (n=="busy") return !w.command({A::lightning,1});
    if (n=="echo") { advance(w,6); CHECK(!w.frame().flash); advance(w,5); return w.frame().flash; }
    if (n=="delay") { advance(w,119); CHECK(!w.frame().thunder); w.step(0); return w.frame().thunder; }
    if (n=="once") { advance(w,121); return !w.frame().thunder; }
    if (n=="last") { advance(w,18); return !w.frame().flash && w.state().delay==102; }
    return false;
}

bool tunnel(Name n) {
    auto w=sky();
    if (n=="invalid") return !w.command({A::zone,9}) && w.frame().zone==1;
    if (n=="same") return w.command({A::zone,1}) && !w.state().transition;
    advance(w,300);
    CHECK(w.command({A::zone,5}));
    if (n=="start") return near(w.frame().color.sky[0],0) && w.frame().rain>.99;
    if (n=="fade") { advance(w,60); return near(w.frame().color.sky[0],.2); }
    if (n=="edge") { advance(w,113); CHECK(!w.frame().shelter); w.step(0); return w.frame().shelter; }
    advance(w,120);
    const auto wet=w.state().water;
    if (n=="off") return w.frame().shelter && !w.frame().rain && !w.frame().wet && !w.frame().wind &&
                           !w.frame().reflection && !w.frame().color.sun[0];
    if (n=="cover") { advance(w,500); return w.state().water==wet && w.frame().tick==920; }
    if (n=="lamps") { CHECK(w.command({A::fair,100})); return w.frame().traffic_lights; }
    if (n=="return") { CHECK(w.command({A::zone,2})); advance(w,120);
        return w.frame().zone==2 && !w.frame().shelter && w.state().water>wet; }
    if (n=="auto") { CHECK(w.command({A::zone,0})); advance(w,120); return w.frame().zone==1; }
    return false;
}

bool controls(Name n) {
    auto w=sky();
    if (n=="unknown") return !w.command({static_cast<A>(90)});
    if (n=="payload") return !w.command({A::high,1});
    if (n=="days") return !w.command({A::days,101});
    if (n=="fair") return !w.command({A::fair,101});
    if (n=="low") return w.command({A::low}) && w.frame().lights==Beam::low;
    if (n=="toggle") return w.command({A::low}) && w.command({A::low}) && w.frame().lights==Beam::off;
    if (n=="high") return w.command({A::high}) && w.frame().lights==Beam::high;
    if (n=="dip") return w.command({A::high}) && w.command({A::high}) && w.frame().lights==Beam::low;
    if (n=="off") return w.command({A::high}) && w.command({A::off}) && w.frame().lights==Beam::off;
    if (n=="dry") CHECK(w.command({A::fair,100}));
    CHECK(w.command({A::wiper}));
    if (n=="edge") { w.step(0); return w.frame().wiping && w.frame().swipe && near(w.frame().wiper,.0125); }
    if (n=="dry") { advance(w,40); return !w.frame().glass && w.frame().wiper==.5; }
    if (n=="clean") { advance(w,79,20); return !w.frame().glass; }
    advance(w,80);
    if (n=="apex") return w.frame().wiper==1 && !w.frame().swipe;
    w.step(0);
    if (n=="sound") return w.frame().swipe && near(w.frame().wiper,.9875);
    CHECK(w.command({A::wiper}));
    if (n=="return") return !w.frame().wiping && w.frame().wiper>0;
    advance(w,79);
    if (n=="park") return !w.frame().wiper && !w.frame().wiping;
    if (n=="idle") { advance(w,20); return !w.frame().wiper && w.frame().glass>0; }
    return false;
}

bool wet(Name n) {
    Grip g;
    for (unsigned r=0;r<6;++r) g.limit[r].fill(r%2 ? .25f : .75f);
    Ground p{1,false,false,1.,.04,.5};
    if (n=="less") p.moisture=-.01;
    if (n=="more") p.moisture=1.01;
    if (n=="nan") p.moisture=NAN;
    if (n=="dry") p.moisture=0;
    if (n=="full") p.moisture=1;
    if (n=="forced") p.wet=true;
    if (n=="missing") p.kind=0;
    if (n=="custom" || n=="clay" || n=="paving") p.custom=true;
    if (n=="clay") p.kind=2;
    if (n=="paving") p.kind=8;
    const auto tyre=n=="road" ? Tyre::road : n=="soil" ? Tyre::dirt : Tyre::standard;
    auto r=surface(g,tyre,p,n=="worn" ? 0 : 1,0,0);
    if (n=="nan" || n=="less" || n=="more") return !r;
    CHECK(r);
    const auto mu=r->friction/1.4;
    if (n=="dry") return near(mu,.75) && !r->row;
    if (n=="full" || n=="forced") return near(mu,.25) && r->row==1;
    if (n=="missing") return near(mu,.4);
    if (n=="custom" || n=="paving") return near(mu,.8);
    if (n=="clay") return near(mu,1.);
    if (n=="worn") return near(mu,.3);
    return near(mu,.5) && r->row==2*unsigned(tyre);
}

bool persist(Name n) {
    auto w=sky();
    auto d=data();
    CHECK(w.command({A::wiper}) && w.command({A::high}) && w.command({A::zone,2}) &&
          w.command({A::lightning,170}) && w.command({A::days,42}));
    advance(w,11,45);
    auto bytes=save_weather(w,100);
    auto view=[&] { return base::ByteView{bytes.data(),bytes.size()}; };
    if (n=="size") return bytes.size()==104 && valid_weather_file(view());
    if (n=="short") {
        for (std::size_t i=0;i<bytes.size();++i) if (valid_weather_file({bytes.data(),i})) return false;
        return true;
    }
    if (n=="flip") {
        for (auto& b:bytes) { b^=1; if (valid_weather_file(view())) return false; b^=1; }
        return true;
    }
    if (n=="long") { bytes.push_back(0); return !valid_weather_file(view()); }
    if (n=="key") { ++d.key; return !read_weather(d,100,view()); }
    if (n=="edition") return !read_weather(d,101,view());
    auto restored=read_weather(d,100,view());
    CHECK(restored);
    if (n=="equal") return save_weather(*restored,100)==bytes;
    if (n=="phase") return restored->frame().wiper==w.frame().wiper && restored->frame().lights==Beam::high &&
                           restored->frame().flash && near(restored->frame().color.sky[0],w.frame().color.sky[0]);
    if (n=="future") {
        advance(*restored,433,11); advance(w,433,11);
        return save_weather(*restored,100)==save_weather(w,100);
    }
    auto s=w.state();
    if (n=="clock") s.solar=86400ull*s.day_ticks();
    if (n=="period") s.options.period_ms=1;
    if (n=="zone") s.options.zone=9;
    if (n=="previous") s.previous=0;
    if (n=="transition") s.transition=121;
    if (n=="blade") s.stroke=160;
    if (n=="delay") s.delay=601;
    if (n=="flash") s.flash=19;
    if (n=="lights") s.lights=static_cast<Beam>(3);
    if (n=="wet") s.water=3601;
    if (n=="glass") s.glass=10001;
    if (n=="date") s.day=1000000000;
    return !Weather::resume(d,s);
}

bool audio(Name n) {
    if (n=="pad" || n=="extra") {
        Bytes wave{'R','I','F','F',40,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
               1,0,1,0,0x22,0x56,0,0,0x22,0x56,0,0,1,0,8,0,'d','a','t','a',3,0,0,0,0,128,255,0};
        if (n=="extra") wave[40]=2;
        const auto result=formats::parse_wave("x",{wave.data(),wave.size()});
        if (n=="extra") return std::holds_alternative<base::Diagnostic>(result);
        return std::get<formats::Wave>(result).mono==std::vector<std::int16_t>({-32768,0,32512});
    }
    Mixer mix;
    PcmBlock b{};
    WeatherBank bank;
    for (auto& c:bank.clips) c={24000,{10000}};
    WeatherFrame f;
    f.tick=1;
    f.rain=1;
    if (n=="empty") bank={};
    if (n=="silent" || n=="gust" || n=="roof") f.rain=0;
    if (n=="roof") f.shelter=true;
    if (n=="gust" || n=="roof") f.wind=-1;
    if (n=="echo" || n=="once") f.thunder=true;
    if (n=="swipe" || n=="in") f.swipe=true;
    if (n=="limit") b.fill(32000);
    const bool audible=mix.ambient(b,bank,f,0,n=="cabin" || n=="in");
    if (n=="empty" || n=="silent" || n=="roof") return !audible && !b.front();
    CHECK(audible);
    if (n=="rain") return b[0]==3600 && b.back()==3600;
    if (n=="gust") return b[0]==2100;
    if (n=="echo") return b[0]==9700 && b[1]==3600;
    if (n=="once") { b={}; f.thunder=false; ++f.tick; return mix.ambient(b,bank,f,0,false) && b[0]==3600; }
    if (n=="swipe") return b[0]==5100;
    if (n=="in") return b[0]>6300;
    if (n=="cabin") return b[0]<2000;
    if (n=="limit") return b[0]==32767;
    if (n=="duplicate") return !mix.ambient(b,bank,f,0,false) && b[0]==3600;
    return false;
}

bool scene(Name n) {
    Scene world;
    const auto rig=append_truck(world,.33f);
    TripState s{};
    s.z=3.71;
    s.contacts=4;
    s.braking=n=="stop";
    if (n=="reverse") s.drive.gear=0;
    auto w=sky(50400,0,n=="tunnel" ? 5 : 1);
    if (n=="high" || n=="cabin") CHECK(w.command({A::high}));
    if (n=="tail") CHECK(w.command({A::low}));
    if (n=="flash") CHECK(w.command({A::lightning,1}));
    const auto f=follow(world,rig,s,s,1,1.5f,n=="cabin",n=="normal" ? nullptr : &w.frame()).frame;
    auto shown=[&](std::size_t mesh) {
        return std::any_of(f.commands.begin(),f.commands.end(),[&](auto& c){return c.mesh==mesh;});
    };
    if (n=="normal") return !f.weather && shown(rig.sky) && !shown(rig.running);
    if (n=="sky") return f.weather && !shown(rig.sky) && !shown(rig.lamps);
    if (n=="stop") return shown(rig.lamps) && !shown(rig.reverse);
    if (n=="reverse") return shown(rig.reverse) && !shown(rig.lamps);
    if (n=="tail") return shown(rig.running) && !shown(rig.lamps);
    if (n=="high") return f.weather->lights==Beam::high && shown(rig.running);
    if (n=="tunnel") return f.weather->shelter && !f.weather->rain;
    if (n=="cabin") return f.cabin && !shown(rig.body) && !shown(rig.running);
    if (n=="panel") return std::any_of(f.commands.begin(),f.commands.end(),
        [&](auto& c){return c.mesh==rig.dash && c.unlit;});
    if (n=="damp") return f.tint[0]<.5f && f.tint[0]>.25f;
    if (n=="flash") return f.tint[0]>1 && f.sky[2]>.9f;
    if (n=="fog") return f.fog_start==20 && f.fog_end==400;
    return false;
}
bool delivery(Name n) {
    auto d=job(service_stand::truck(),capital,0,item);
    if (n=="disabled") return !dashboard(d).weather && !d.sky_command({A::low});
    CHECK(d.enable_weather(sky(86399,0,1,0)));
    if (n=="repeat") return !d.enable_weather(sky());
    if (n=="idle") { d.step(DepotAction::none,DriveKey::release); return !d.weather()->frame().tick; }
    d.step(DepotAction::load);
    auto panel=dashboard(d);
    if (n=="load") return panel.weather && panel.weather->tick==1;
    if (n=="midnight") return panel.weather->day==1 && panel.weather->second==9;
    if (n=="command") return d.sky_command({A::wiper}) && dashboard(d).weather->wiping;
    if (n=="lamps") return d.sky_command({A::low}) && dashboard(d).weather->lights==Beam::low;
    if (n=="finished") {
        while (!d.finished() && d.state().tick<8000) d.step();
        const auto ticks=d.weather()->frame().tick;
        d.step(); return d.finished() && ticks==d.weather()->frame().tick && !d.sky_command({A::low});
    }
    auto e=job(service_stand::truck(),capital,0,item);
    CHECK(e.enable_weather(sky(86399,100,1,100)));
    e.step(DepotAction::load);
    for (unsigned i=0;i<200;++i) { d.step(); e.step(); }
    const auto a=dashboard(d),b=dashboard(e);
    if (n=="clock") return a.tick==b.tick && a.weather->second!=b.weather->second;
    if (n=="deadline") return a.order && b.order && a.order->left_ticks==b.order->left_ticks;
    if (n=="replay") return d.state().drive.speed_m_s==e.state().drive.speed_m_s &&
                             a.cash_micro==b.cash_micro && a.weather->wet>b.weather->wet;
    return false;
}
bool cli(Name n) {
    sky_io::Options opts;
    std::vector<std::string> args;
    if (n=="implicit") args={"--sky","low@1"};
    if (n=="zero") args={"--fair","0","--climate","0","--clock-second","0"};
    if (n=="zone") args={"--climate","9"};
    if (n=="fair") args={"--fair","-1"};
    if (n=="hour") args={"--clock-second","86400"};
    if (n=="day") args={"--day-length","101"};
    if (n=="tick") args={"--sky","low@0"};
    if (n=="malformed") args={"--sky","wiper"};
    if (n=="unknown") args={"--sky","snow@1"};
    if (n=="duplicate") args={"--fair","0","--fair","23"};
    if (n=="missing") args={"--weather-load"};
    if (n=="out_of_order") args={"--sky","off@2","--sky","low@1"};
    if (n=="same_tick") args={"--sky","wiper@2","--sky","high@2"};
    try {
        for (std::size_t i=0;i<args.size();++i) if (!opts.accept(args,i)) return false;
    } catch (const std::invalid_argument&) { return n!="implicit" && n!="zero" && n!="same_tick"; }
    if (n=="same_tick") {
        std::size_t cursor=0;
        auto w=sky();
        opts.at(2,cursor,[&](SkyCommand c){return w.command(c);});
        return cursor==2 && w.frame().wiping && w.frame().lights==Beam::high;
    }
    return opts.enabled && (n=="implicit" || (n=="zero" && opts.fair==0u && opts.zone==0u && opts.start==0u));
}

bool test(Name key) {
    const auto sep=key.find('.');
    if (sep==key.npos) return false;
    const auto group=key.substr(0,sep),n=key.substr(sep+1);
    if (group=="config") return config(n);
    if (group=="files") return files(n);
    if (group=="calendar") return calendar(n);
    if (group=="storm") return storm(n);
    if (group=="tunnel") return tunnel(n);
    if (group=="controls") return controls(n);
    if (group=="wet") return wet(n);
    if (group=="persist") return persist(n);
    if (group=="audio") return audio(n);
    if (group=="scene") return scene(n);
    if (group=="delivery") return delivery(n);
    if (group=="cli") return cli(n);
    return false;
}
int survey(const char* root) {
    auto source=std::get<std::unique_ptr<ports::IReadStore>>(adapters::open_directory(std::filesystem::u8path(root)));
    auto d=std::get<Climate>(assets::load_climate(*source));
    const auto& s=d.settings;
    std::cout << s.start_seconds << ' ' << s.days << ' ' << s.fair << ' ' << s.period_ms << '\n';
    const auto sounds=std::get<WeatherBank>(assets::load_weather_effects(*source));
    for (auto& sample:sounds.clips) {
        std::uint64_t total=0;
        for (int v:sample.pcm) total+=static_cast<unsigned>(std::abs(v));
        std::cout << sample.rate << ' ' << sample.pcm.size() << ' ' << total << '\n';
    }
    for (unsigned z=1;z<=8;++z) for (unsigned fair:{0u,100u})
        for (unsigned h:{2u,6u,10u,14u,18u,22u}) {
            d.settings.zone=z;
            d.settings.fair=fair;
            d.settings.start_seconds=h*3600;
            auto w=Weather::create(d).value();
            std::cout << "{\"hour\":" << h << ",\"fair\":" << fair;
            sky_io::write(std::cout,w.frame());
            std::cout << "}\n";
        }
    return 0;
}
} // namespace

int main(int argc,char** argv) {
    if (argc==3 && std::string_view(argv[1])=="--climate") return survey(argv[2]);
    return atomic_main(argc,argv,test);
}
