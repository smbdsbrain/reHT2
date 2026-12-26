#include "sport.hpp"
#include <reht2/adapters/datagram.hpp>
#include <reht2/adapters/directory.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/sport.hpp>
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace sporting {
namespace {
using namespace session;
using namespace adapters;
using Clock=std::chrono::steady_clock;
using Ms=std::chrono::milliseconds;
const char* modes[]={"circuit","trial","ball"};
const char* phases[]={"lobby","loading","countdown","playing","results","closed"};
const char* errors[]={"ok","closed","incompatible","duplicate","full","invalid"};
void require(bool v,const char* why) { if (!v) throw std::invalid_argument(why); }
unsigned number(const std::string& text,unsigned maximum) {
    unsigned v=0;
    const auto e=text.data()+text.size();
    const auto r=std::from_chars(text.data(),e,v);
    require(r.ec==std::errc{} && r.ptr==e && v<=maximum,"invalid number");
    return v;
}

Options parse(const std::vector<std::string>& args) {
    Options o;
    for (std::size_t i=1;i<args.size();++i) {
        const auto& arg=args[i];
        const auto get=[&]() -> const std::string& {
            require(i+1<args.size(),"missing value"); return args[++i];
        };
        if (arg=="--data") o.data=std::filesystem::u8path(get());
        else if (arg=="--mode") {
            auto& m=get();
            const auto v=std::find(std::begin(modes),std::end(modes),m);
            require(v!=std::end(modes),"expected circuit, trial or ball");
            o.rules.sport=Sport(v-std::begin(modes));
        } else if (arg=="--direction") o.rules.direction=number(get(),2);
        else if (arg=="--difficulty") o.rules.difficulty=number(get(),2);
        else if (arg=="--traffic") o.rules.traffic=number(get(),100);
        else if (arg=="--night") o.rules.night=true;
        else if (arg=="--wet") o.rules.wet=true;
        else if (arg=="--players") o.count=number(get(),seats);
        else if (arg=="--vehicle") o.player.slot=number(get(),42);
        else if (arg=="--paint") o.player.paint=number(get(),7);
        else if (arg=="--name") o.player.name=get();
        else if (arg=="--pilot") o.pilot=true;
        else if (arg=="--auto-start") o.auto_start=true;
        else if (arg=="--throttle") { o.input.pedals.selector=Selector::drive; o.input.pedals.throttle=number(get(),1000); }
        else if (arg=="--reverse") o.input.pedals.selector=Selector::reverse;
        else if (arg=="--brake") o.input.pedals.brake=number(get(),1000);
        else if (arg=="--left") o.input.turn=Turn::left;
        else if (arg=="--right") o.input.turn=Turn::right;
        else if (arg=="--ticks") o.ticks=number(get(),hz*7200);
        else if (arg=="--host") { o.serve=true; o.port=number(get(),65535); }
        else if (arg=="--bind") o.bind=get();
        else if (arg=="--join") { o.remote=get(); o.port=number(get(),65535); }
        else if (arg=="--wait-ms") o.timeout=number(get(),600000);
        else if (arg=="--ready-ms") o.delay=number(get(),60000);
        else if (arg=="--headless") o.headless=true;
        else if (arg=="--inspect") o.inspect=true;
        else if (arg=="--view") o.view=true;
        else if (arg=="--quality") o.quality=number(get(),2);
        else if (arg=="--capture") o.capture=std::filesystem::u8path(get());
        else throw std::invalid_argument("unknown option "+arg);
    }
    require(!o.data.empty() && o.rules.valid() && o.count>=2 && o.timeout>=250,"invalid match options");
    require(o.remote.empty() || (o.port && !o.serve),"invalid join");
    require(sim::racer_name(o.player.name),"invalid name");
    if (!o.capture.empty()) {
        namespace fs=std::filesystem;
        require(!o.serve && o.remote.empty() && !o.headless && !fs::exists(fs::symlink_status(o.capture)),"invalid capture");
        for (auto p=fs::canonical(fs::absolute(o.capture).parent_path());;p=p.parent_path()) {
            require(!fs::equivalent(p,o.data),"capture in game folder");
            if (p==p.root_path()) break;
        }
    }
#ifndef REHT2_GLES2
    require(o.capture.empty(),"capture requires GLES2");
    o.headless=true;
#endif
    if (o.headless || !o.capture.empty()) o.auto_start=true;
    if ((o.headless || !o.capture.empty()) && !o.ticks && o.remote.empty()) o.ticks=1200;
    return o;
}

void inspect(const Context& c) {
    auto& a=c.arena;
    std::cout << std::setprecision(12) << "{\"sport\":" << std::quoted(modes[unsigned(a.sport)])
              << ",\"key\":\"" << std::hex << a.key << std::dec << "\",\"walls\":" << a.track.walls.size()
              << ",\"faces\":" << a.track.surface.size() << ",\"layout\":[";
    if (a.sport==Sport::circuit) {
        for (unsigned i=0;i<seats;++i) {
            const auto& p=a.track.grid[i].pose;
            std::cout << (i?",[":"[") << p.x << ',' << p.y << ',' << p.z << "]";
        }
        std::cout << "],\"lap\":" << a.track.lap.metres << ",\"gates\":[";
        for (unsigned i=0;i<5;++i) std::cout << (i?",":"") << a.track.gates[i].station;
    } else if (a.sport==Sport::trial) {
        for (unsigned i=0;i<seats;++i) {
            const auto& lane=a.routes[i];
            const auto& p=lane.grid;
            std::cout << (i?",[":"[") << p.x << ',' << p.y << ',' << lane.road.legs.size();
            for (auto n:lane.ends) std::cout << ',' << n;
            std::cout << ',' << *a.land->height(p.x,p.y) << "]";
        }
        std::cout << "],\"gates\":[";
        for (unsigned i=0;i<3;++i) {
            auto b=a.boxes[i];
            std::cout << (i?",[":"[") << b.west << ',' << b.east << ',' << b.south << ',' << b.north << ']';
        }
    } else {
        for (unsigned i=0;i<a.rink.size();++i) {
            auto r=a.rink[i];
            std::cout << (i?",[":"[") << r.edge.a[0] << ',' << r.edge.a[1] << ',' << r.award << ']';
        }
        std::cout << "],\"target\":" << sim::victory << ",\"sphere\":[" << a.centre[0] << ',' << a.centre[1] << ',' << a.centre[2] << ',' << a.radius;
    }
    std::cout << "]}\n";
}
unsigned index(const SportFrame& f,unsigned id) {
    for (unsigned i=0;i<seats;++i) if (f.cars[i].id==id) return i;
    throw std::runtime_error("lost participant");
}
struct Manoeuvre {
    unsigned moving=0,until=0;
    bool reverse=false,straight=false;
};
SportInput pilot(const Arena& field,const SportFrame& f,unsigned id,Manoeuvre& move) {
    const auto i=index(f,id);
    const auto& e=f.cars[i];
    const auto& p=e.pose;
    double x=f.ball.x,y=f.ball.y;
    double target=17;
    if (field.sport!=Sport::ball) {
        const bool ring=field.sport==Sport::circuit;
        const auto& r=ring ? field.track.lap : field.routes[i].road;
        const auto aim=[&](double dist) {
            auto at=e.station+static_cast<unsigned>(dist*1000.);
            if (ring) at%=r.length();
            at=std::min(at,r.length());
            auto j=std::lower_bound(r.marks.begin()+1,r.marks.end(),at,
                                    [](const RoadMark& a,unsigned s){return a.mm<s;});
            const auto& prev=*(j-1);
            const auto u=double(at-prev.mm)/(j->mm-prev.mm);
            return Location{prev.xyz[0]+u*(j->xyz[0]-prev.xyz[0]),prev.xyz[1]+u*(j->xyz[1]-prev.xyz[1]),0};
        };
        const auto q=aim(5+std::max(0.,e.speed)*.72),far=aim(38.);
        x=q[0]; y=q[1];
        const auto bend=std::abs(std::remainder(std::atan2(far[1]-p.y,far[0]-p.x)-p.yaw,6.28318530718));
        target=std::clamp(21.-bend*42.,5.,21.);
    }
    const auto angle=std::remainder(std::atan2(y-p.y,x-p.x)-p.yaw,6.28318530718);
    const auto turn=angle-p.wheel*.85-p.yaw_rate*.20;
    const bool back=field.sport==Sport::ball && std::abs(angle)>1.85;
    if (std::abs(angle)>.6) target=5;
    const auto steer=back ? -std::remainder(angle+3.14159265359,6.28318530718) : turn;
    SportInput d;
    if (field.sport==Sport::ball) {
        // A stopped pair can keep pushing nose to nose. Give one truck
        // time to clear the contact before the other starts backing out.
        if (std::abs(e.speed)>.35) move.moving=f.elapsed;
        // If the ball is inside our turning circle, first drive away in
        // a straight line. Turning at full lock would orbit a stationary ball.
        const auto side=std::abs(std::cos(angle))<.51 && std::hypot(x-p.x,y-p.y)<11.;
        if ((side || f.elapsed>move.moving+hz*(2+i%3)) && f.elapsed>=move.until) {
            move.reverse=!back;
            move.straight=side;
            move.until=f.elapsed+hz*2;
            move.moving=move.until;
        }
        if (f.elapsed<move.until) {
            d.turn=move.straight ? Turn::centre : Turn::right;
            d.pedals.selector=move.reverse ? Selector::reverse : Selector::drive;
            d.pedals.throttle=1000;
            return d;
        }
    }
    d.turn=steer>.008 ? Turn::left : steer<-.008 ? Turn::right : Turn::centre;
    d.pedals.selector=back ? Selector::reverse:Selector::drive;
    if (std::abs(e.speed)>target+.6) d.pedals.brake=600;
    else if (std::abs(e.speed)<target) d.pedals.throttle=1000;
    return d;
}
std::unique_ptr<Display> create(const Context& c,const SportFrame& f,unsigned me) {
#ifdef REHT2_GLES2
    if (!c.o.headless && c.o.capture.empty()) return screen(c,f,me);
#else
    (void)c; (void)f; (void)me;
#endif
    return {};
}
void report(const Context& c,const SportFrame& f,unsigned me,bool final=true) {
    if (c.o.view) render_check(c,f,me);
#ifdef REHT2_GLES2
    if (!c.o.capture.empty()) screen(c,f,me)->draw(f);
#endif
    auto update=ServerUpdate{sim::Admission::ok,1,1,1,c.dataset,false,f};
    auto wire=encode(update);
    const auto state=snapshot({wire.data(),wire.size()});
    require(state.has_value(),"invalid host snapshot");
    assets::Fingerprint key;
    for (auto b:wire) key.byte(b);
    std::cout << "{\"sport\":" << std::quoted(modes[unsigned(f.options.sport)]) << ",\"state\":\""
              << std::hex << key.value() << std::dec << "\",\"me\":" << me << ",\"stage\":" << std::quoted(phases[unsigned(f.stage)])
              << ",\"round\":" << f.round << ",\"tick\":" << f.tick << ",\"elapsed\":" << f.elapsed
              << ",\"winner\":" << f.winner << ",\"final\":" << int(final) << ",\"rules\":[" << f.options.direction << ','
              << f.options.difficulty << ',' << f.options.traffic << ',' << f.options.wet << ',' << f.options.night
              << "],\"ball\":[" << f.ball.x << ',' << f.ball.y << ',' << f.ball.owner << ',' << f.ball.goals
              << ',' << f.ball.award << "],\"cars\":[";
    bool first=true;
    for (const auto& e:f.cars) if (e.id) {
        std::cout << (first?"{":",{") << "\"name\":" << std::quoted(e.player.name) << ",\"id\":" << e.id
                  << ",\"vehicle\":" << e.player.slot << ",\"paint\":" << e.player.paint << ",\"place\":" << e.rank
                  << ",\"ready\":" << e.ready << ",\"out\":" << e.out << ",\"x\":" << std::lround(1000*e.pose.x)
                  << ",\"y\":" << std::lround(1000*e.pose.y) << ",\"z\":" << std::lround(1000*e.pose.z)
                  << ",\"speed\":" << std::lround(e.speed*1000) << ",\"lap\":" << e.laps << ",\"gate\":" << e.progress
                  << ",\"finish\":" << e.finish << ",\"contacts\":" << e.contacts << ",\"penalty\":" << e.penalty
                  << ",\"score\":" << e.score << '}';
        first=false;
    }
    std::cout << "]}\n";
}
void send(const Socket& link,Address destination,const Packet& b) {
    if (!link.send(destination,{b.data(),b.size()})) throw std::runtime_error("UDP send failed");
}
struct Peer {
    Address address{};
    unsigned nonce=0,id=0,sequence=0;
    Clock::time_point last{};
    SportInput input{};
    unsigned keys=0,received=0;
};

struct Room {
    const Context& c;
    sim::Contest match;
    std::unique_ptr<Socket> socket{};
    std::array<Peer,seats> peers{};
    std::array<SportControls,seats> controls{};
    unsigned serial=0;
    explicit Room(const Context& ctx):c(ctx),match(c.arena,c.data.vehicles,c.o.rules,c.dataset) {
        const auto host=match.join(c.o.player,c.dataset,sim::Contest::protocol);
        require(host.id==1,"unsupported driver");
        if (c.o.serve) {
            socket=std::make_unique<Socket>(Address::parse(c.o.bind,c.o.port));
            std::cout << "{\"port\":" << socket->port() << "}" << std::endl;
        } else for (unsigned i=1;i<c.o.count;++i) {
            auto name="CPU-"+std::to_string(i);
            if (sim::same_name(name,c.o.player.name)) name="Bot-"+std::to_string(i);
            const auto joined=match.join({name,c.o.player.slot,i},c.dataset,sim::Contest::protocol);
            require(joined.id==i+1,"cannot add pilot");
        }
    }
    void publish(bool done=false) {
        if (!socket) return;
        ++serial;
        for (const auto& peer:peers) if (peer.id) {
            send(*socket,peer.address,encode(ServerUpdate{sim::Admission::ok,peer.nonce,serial,peer.id,
                                                         c.dataset,done,match.frame()}));
        }
    }
    void service() {
        if (!socket) return;
        const auto now=Clock::now();
        Datagram d;
        for (int k=0;k<64 && socket->receive(d);++k) {
            const auto client=command({d.bytes.data(),d.size});
            if (!client) continue;
            const auto& m=*client;
            auto it=std::find_if(peers.begin(),peers.end(),[&](const Peer& p){
                return p.id && p.address==d.source && p.nonce==m.nonce;
            });
            if (it==peers.end()) {
                if (m.request!=Request::join) continue;
                const auto entry=match.frame().count()>=c.o.count ? sim::Entry{sim::Admission::full,0}
                                                               : match.join(m.player,m.dataset,sim::Contest::protocol);
                if (!entry.id) {
                    send(*socket,d.source,encode(ServerUpdate{entry.result,m.nonce,++serial,0,c.dataset,true,{}}));
                } else {
                    peers[match.place(entry.id)]={d.source,m.nonce,entry.id,m.sequence,now};
                    publish();
                }
                continue;
            }
            if (m.sequence<=it->sequence || m.dataset!=c.dataset || (m.id && m.id!=it->id)) continue;
            it->sequence=m.sequence; it->last=now;
            if (m.request==Request::leave) { match.leave(it->id); *it={}; }
            if (m.request==Request::ready) match.ready(it->id,m.round);
            if (m.request==Request::drive && m.round==match.frame().round &&
                (match.frame().stage==Stage::playing || match.frame().stage==Stage::countdown)) {
                it->received=match.frame().tick;
                it->input=m.input;
                it->keys=m.keys;
            }
        }
        for (auto& p:peers) if (p.id && now-p.last>Ms(c.o.timeout)) {
            match.leave(p.id);
            p={};
        }
    }
};
SportInput input(const Context& c,const Display* w,const SportFrame& f,unsigned me,Manoeuvre& move) {
    if (c.o.pilot) return pilot(c.arena,f,me,move);
    return w ? w->input : c.o.input;
}

void host(const Context& c) {
    Room room(c);
    auto& game=room.match;
    const auto& f=game.frame();
    auto until=Clock::now()+Ms(c.o.timeout);
    while (f.count()<c.o.count) {
        require(Clock::now()<until,"timed out waiting for participants");
        room.service();
        room.publish();
        std::this_thread::sleep_for(Ms(15));
    }
    bool done=false;
    for (;;) {
        room.controls={};
        std::array<Manoeuvre,seats> moves{};
        for (auto& p:room.peers) { p.keys=0; p.received=0; p.input={}; }
        require(game.load(1),"bad course or insufficient drivers");
        auto w=create(c,f,1);
        for (unsigned i=0;i<seats;++i) if (f.cars[i].id && (!room.socket || !i))
            game.ready(f.cars[i].id,f.round);
        until=Clock::now()+Ms(c.o.timeout);
        while (f.stage==Stage::loading) {
            room.service();
            if (w) {
                w->poll();
                if (w->quit) { game.leave(1); break; }
                w->draw(f);
            }
            if ((c.o.auto_start || (w && w->start)) && game.start(1)) break;
            if (w) w->start=false;
            room.publish();
            if (c.o.headless) require(Clock::now()<until,"timed out waiting for readiness");
            std::this_thread::sleep_for(Ms(15));
        }
        const auto begin=Clock::now();
        auto draw=begin;
        while (f.stage==Stage::countdown || f.stage==Stage::playing || f.stage==Stage::results) {
            if (c.o.ticks && f.tick>=c.o.ticks) { done=true; break; }
            room.service();
            if (w) {
                w->poll();
                if (w->quit) { game.leave(1); break; }
                if (f.stage==Stage::results && w->again) {
                    if (f.count()>=2 && game.cancel(1)) break;
                }
                w->again=false;
            }
            if (f.stage==Stage::results) {
                if (!w) { done=true; break; }
                room.publish();
                w->draw(f);
                std::this_thread::sleep_for(Ms(16));
                continue;
            }
            if (f.cars[0].active()) {
                auto d=input(c,w.get(),f,1,moves[0]);
                if (f.tick+1>=sim::green_tick && w && !c.o.pilot)
                    d=room.controls[0].sample(d,w->keys,f.cars[0].speed);
                game.control(1,f.round,f.tick+1,d);
            }
            if (room.socket) for (unsigned i=1;i<seats;++i) {
                const auto& p=room.peers[i];
                if (!p.id || !f.cars[i].active() || f.tick+1<sim::green_tick) continue;
                const auto recent=p.received+hz/2>=f.tick;
                auto d=room.controls[i].sample(recent ? p.input : SportInput{},recent ? p.keys : 0,f.cars[i].speed);
                game.control(p.id,f.round,f.tick+1,d);
            }
            if (!room.socket) for (unsigned i=1;i<c.o.count;++i) {
                const auto& e=f.cars[i];
                if (e.active()) game.control(e.id,f.round,f.tick+1,pilot(c.arena,f,e.id,moves[i]));
            }
            require(game.step(),"sport simulation failed");
            if (!(f.tick%4)) room.publish();
            if (w && Clock::now()>=draw) { w->draw(f); draw=Clock::now()+Ms(14); }
            if (w || room.socket) std::this_thread::sleep_until(begin+std::chrono::microseconds(1000000ull*f.tick/hz));
        }
        if (f.stage!=Stage::lobby || f.count()<2) break;
    }
    if (room.socket) for (unsigned i=0;i<5;++i) {
        room.publish(true); std::this_thread::sleep_for(Ms(8));
    }
    report(c,f,1,done);
}

void client(const Context& c) {
    Socket socket(Address::parse(c.o.bind,0));
    const auto server=Address::parse(c.o.remote,c.o.port);
    ClientUpdate cmd;
    cmd.player=c.o.player;
    cmd.dataset=c.dataset;
    cmd.nonce=static_cast<unsigned>(Clock::now().time_since_epoch().count())|1u;
    Spectator local(cmd.nonce,cmd.dataset);
    auto& f=local.frame();
    Datagram d;
    auto last=Clock::now(),next=last,draw=last,ready=last;
    std::unique_ptr<Display> w;
    unsigned loaded=0;
    Manoeuvre move;
    while (!local.final()) {
        auto now=Clock::now();
        for (int j=0;j<64 && socket.receive(d);++j) {
            if (!(server==d.source)) continue;
            auto update=snapshot({d.bytes.data(),d.size});
            if (!update || update->nonce!=cmd.nonce) continue;
            if (update->result!=sim::Admission::ok) throw std::runtime_error(errors[unsigned(update->result)]);
            if (local.accept(std::move(*update))) last=now;
        }
        if (local.final()) break;
        if (now-last>Ms(c.o.timeout)) throw std::runtime_error("host timeout");
        cmd.id=local.id(); cmd.round=f.round;
        if (f.stage>=Stage::loading && loaded!=f.round) {
            w=create(c,f,cmd.id);
            loaded=f.round;
            move={};
            ready=Clock::now()+Ms(c.o.delay);
            next=now;
        }
        if (w) {
            w->poll();
            if (w->quit) {
                cmd.request=Request::leave;
                for (int k=0;k<3;++k) { ++cmd.sequence; send(socket,server,encode(cmd)); }
                break;
            }
            if (now>=draw && f.stage>=Stage::loading) { w->draw(f); draw=now+Ms(14); }
        }
        if (now>=next) {
            if (!cmd.id) cmd.request=Request::join;
            else if (f.stage==Stage::loading && now>=ready) cmd.request=Request::ready;
            else {
                cmd.request=Request::drive;
                cmd.keys=w && !c.o.pilot ? w->keys : 0;
                if (f.stage==Stage::playing || f.stage==Stage::countdown) cmd.input=input(c,w.get(),f,cmd.id,move);
            }
            ++cmd.sequence;
            send(socket,server,encode(cmd));
            next=now+Ms(cmd.id ? 12 : 60);
        }
        std::this_thread::sleep_for(Ms(2));
    }
    report(c,f,local.id(),local.final());
}
} // namespace

int run(const std::vector<std::string>& args) {
    if (args.size()==2 && args[1]=="--help") {
        std::cout << "reht2_sport --data ROOT --mode circuit|trial|ball [--direction 1|2] [--players 2..8]\n"
                     "  [--host PORT | --join IPv4 PORT] [--bind IPv4] [--name NAME] [--vehicle SLOT] [--paint 0..7]\n"
                     "  [--headless] [--auto-start] [--ticks N] [--pilot] [--inspect] [--view] [--capture BMP]\n"
                     "  [--wet] [--night] [--traffic 0..100] [--difficulty 0..2] [--throttle 0..1000] [--left|--right]\n";
        return 0;
    }
    auto o=parse(args);
    const auto source=checked(adapters::open_directory(o.data));
    const auto fleet=checked(assets::load_catalog(*source));
    const auto track=checked(assets::arena(*source,o.rules.sport,o.rules.direction));
    assets::Fingerprint key;
    key.word(fleet.tech_key); key.word(checked(assets::edition_key(*source))); key.word(track.key);
    Context c{o,*source,fleet,track,key.value()};
    if (o.inspect) inspect(c);
    else if (!o.remote.empty()) client(c);
    else host(c);
    return 0;
}
} // namespace sporting

#ifdef _MSC_VER
int wmain(int argc,wchar_t** argv)
#else
int main(int argc,char** argv)
#endif
try {
    std::vector<std::string> args;
    for (int i=0;i<argc;++i) args.push_back(std::filesystem::path(argv[i]).u8string());
    return sporting::run(args);
} catch (const reht2::base::Diagnostic& e) {
    std::cerr << e.path << ' ' << e.offset << ' ' << e.field << ' ' << e.reason << '\n';
    return 2;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
