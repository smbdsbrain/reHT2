#include "atomic.hpp"
#include "check.hpp"

#include <reht2/adapters/directory.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/session/delivery.hpp>
#include <reht2/sim/steering.hpp>

#include <cmath>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string_view>
#include <utility>

namespace {
using namespace reht2;
using namespace model;
using namespace session;
using sim::steer;

void drive(TruckPose& p, Turn turn, double speed, unsigned ticks) {
    for (unsigned i=0;i<ticks;++i) CHECK(steer(p,turn,speed/hz));
}

Itinerary straight() {
    Itinerary r;
    r.from="0101";
    r.to="0200";
    r.marks={{{0,0,0},0},{{250,0,0},250000}};
    r.legs={{"unit",250000,false}};
    r.receiver=ReceivingArea{{250,2,0},1,0,7.5,2,2,200};
    return r;
}

base::Result<Delivery> make(Itinerary route) {
    auto truck=synthetic_vehicle();
    truck.slot=21;
    Order o;
    o.from=route.from;
    o.to=route.to;
    o.bill=Waybill{"AUTO_MECCANO",21,285440625,1000000000,40000000000ull,1};
    o.seconds=90;
    return Delivery::create(o,std::move(route),truck);
}

void movement(std::string_view mode) {
    TruckPose p;
    if (mode=="straight") {
        p.yaw=1.57079632679;
        drive(p,Turn::centre,12,hz);
        CHECK(std::abs(p.x)<1e-5 && std::abs(p.y-12)<1e-5);
    } else if (mode=="parked") {
        drive(p,Turn::left,0,hz);
        CHECK(p.x==0 && p.y==0 && p.yaw==0 && p.wheel>.3);
    } else if (mode=="mirror") {
        TruckPose q;
        drive(p,Turn::left,8,90);
        drive(q,Turn::right,8,90);
        CHECK(p.y>1 && p.yaw>0 && p.x==q.x && p.y==-q.y && p.yaw==-q.yaw);
    } else if (mode=="reverse") {
        drive(p,Turn::left,-4,90);
        CHECK(p.x<0 && p.yaw<0 && p.y<0);
    } else if (mode=="centre") {
        drive(p,Turn::right,10,60);
        const auto angle=p.yaw;
        drive(p,Turn::centre,10,240);
        CHECK(p.wheel==0 && std::abs(p.yaw_rate)<.00001 && p.yaw<angle);
    } else if (mode=="counter") {
        drive(p,Turn::right,12,60);
        CHECK(p.wheel<0 && p.yaw<0);
        drive(p,Turn::left,12,120);
        CHECK(p.wheel>0 && p.yaw_rate>0);
    } else if (mode=="speed_lock") {
        TruckPose q;
        drive(p,Turn::left,4,hz);
        drive(q,Turn::left,25,hz);
        CHECK(p.wheel>q.wheel && q.yaw_rate*25<=5.000001 && q.yaw>0);
    } else if (mode=="wrap") {
        p.yaw=3.14;
        drive(p,Turn::left,5,hz);
        CHECK(p.yaw<0 && p.yaw>-3.142);
    } else if (mode=="invalid") {
        CHECK(!steer(p,Turn::left,std::numeric_limits<double>::quiet_NaN()));
        CHECK(!steer(p,static_cast<Turn>(9),.1));
        CHECK(!steer(p,Turn::left,3.));
        CHECK(p.x==0 && p.y==0 && p.wheel==0);
    } else CHECK(false);
}

void path(std::string_view mode) {
    auto r=straight();
    RoadPosition s;
    if (mode=="projection") {
        TruckPose p{3,4,0};
        CHECK(sim::project(r,p,s) && s.mm==3000 && s.offset==4);
        CHECK(p.x==3 && p.y==4);
        CHECK(sim::project(r,{2,-2},s) && s.mm==2000 && s.offset==-2);
    } else if (mode=="grade") {
        r.marks.back().xyz[2]=25;
        CHECK(sim::project(r,{5,2},s) && std::abs(s.grade-.1)<1e-8 && s.height==.5);
    } else if (mode=="parallel") {
        r.marks.push_back({{250,3,10},260000});
        r.marks.push_back({{0,3,10},510000});
        CHECK(sim::project(r,{4,2.9,0},s) && s.mm==4000 && s.height==0);
        s.mm=504000;
        CHECK(sim::project(r,{4,.1,10},s) && s.mm==506000 && s.height==10);
    } else if (mode=="empty") {
        CHECK(!sim::project({}, {}, s));
        r.marks.back().xyz={0,0,0};
        CHECK(!sim::project(r,{},s));
    } else CHECK(false);
}

void dock(std::string_view mode) {
    auto r=straight();
    auto& box=*r.receiver;
    if (mode=="edge") {
        CHECK(sim::inside(box,{242.5,0}));
        CHECK(!sim::inside(box,{242.499,0}));
        CHECK(sim::inside(box,{257.5,4}));
        CHECK(!sim::inside(box,{257.501,4}));
    } else if (mode=="side") {
        CHECK(!sim::inside(box,{250,-.001}));
        CHECK(!sim::inside(box,{250,4.001}));
        CHECK(sim::inside(box,{250,.001}));
    } else if (mode=="elevation") {
        CHECK(!sim::inside(box,{250,2,2.01}));
        CHECK(!sim::inside(box,{250,2,-2.01}));
    } else if (mode=="rotate") {
        box.c=0; box.s=1;
        CHECK(sim::inside(box,{250,8}));
        CHECK(!sim::inside(box,{253,2}));
    } else if (mode=="sweep") {
        CHECK(sim::crosses(box,{242.4,.05},{242.7,-.05}));
        CHECK(!sim::crosses(box,{242.4,.05},{242.51,-.05}));
        CHECK(!sim::crosses(box,{241,-.001},{260,-.001}));
    } else if (mode=="missing") {
        r.receiver.reset();
        CHECK(std::holds_alternative<base::Diagnostic>(make(r)));
    } else if (mode=="other") {
        box.store=300;
        CHECK(std::holds_alternative<base::Diagnostic>(make(r)));
        box.store=201; r.to="0201";
        CHECK(std::holds_alternative<base::Diagnostic>(make(r)));
    } else if (mode=="remote") {
        box.centre[0]=190;
        CHECK(std::holds_alternative<base::Diagnostic>(make(r)));
    } else if (mode=="miss") {
        auto game=std::get<Delivery>(make(r));
        game.step(DepotAction::load);
        while (!game.finished() && game.position()[0]<260)
            game.step(DepotAction::none,DriveKey::up,
                      game.state().tick>=240 && game.state().tick<300 ? Turn::right : Turn::centre);
        CHECK(game.progress()==r.length() && game.position()[1]<-1);
        CHECK(!game.success() && game.state().cargo && !game.transaction_micro());
    } else if (mode=="automatic") {
        auto game=std::get<Delivery>(make(r));
        game.step(DepotAction::load);
        while (!game.finished()) game.step();
        CHECK(game.success() && game.position()[0]>=242.5 && game.position()[0]<243);
        CHECK(game.position()[1]>0 && game.state().drive.speed_m_s>0);
        const auto cash=game.transaction_micro();
        game.step(DepotAction::drop);
        CHECK(cash>0 && game.transaction_micro()==cash && game.events().size()==6);
    } else CHECK(false);
}

void pedal(std::string_view mode) {
    auto zil=synthetic_vehicle();
    zil.slot=21;
    zil.mass_kg=5100;
    auto delay=[&](unsigned kg,double speed,unsigned gap,Keyboard k) {
        auto a=KeyPedals::for_load(zil,kg,k);
        (void)a.step(DriveKey::up,speed);
        for (unsigned i=0;i<gap;++i) (void)a.step(DriveKey::release,speed);
        unsigned i=0;
        while (!a.step(DriveKey::down,speed).brake && i<120) ++i;
        return i;
    };
    constexpr auto v=Keyboard::v2;
    if (mode=="creep") CHECK(delay(1713,1.7,0,v)>delay(1713,3.6,0,v));
    else if (mode=="coast") CHECK(delay(1713,3.6,120,v)<delay(1713,3.6,0,v));
    else if (mode=="mass") CHECK(delay(0,4,0,v)<delay(750,4,0,v) && delay(750,4,0,v)<delay(1713,4,0,v));
    else if (mode=="control") CHECK(delay(1713,4,0,Keyboard::v1)==31 && delay(1713,6,0,v)==31);
    else if (mode=="reset") {
        auto a=KeyPedals::for_load(zil,1713,v);
        (void)a.step(DriveKey::up,6);
        for (unsigned i=0;i<80;++i) (void)a.step(DriveKey::down,6);
        (void)a.step(DriveKey::release,6);
        for (unsigned i=0;i<19;++i) CHECK(!a.step(DriveKey::down,6).brake);
        CHECK(a.step(DriveKey::down,6).brake);
    } else CHECK(false);
}

void player(std::string_view mode) {
    if (mode=="keys") {
        for (auto k:{DriveKey::release,DriveKey::up,DriveKey::kickdown,DriveKey::down})
            for (auto t:{Turn::centre,Turn::left,Turn::right}) {
                const auto cmd=parse_player(player_line({72,DepotAction::none,k,t})+"\r");
                CHECK(cmd && cmd->ticks==72 && cmd->pedal==k && cmd->turn==t);
            }
    } else if (mode=="bounds") {
        CHECK(!parse_player("0 Up Right") && !parse_player("-1 Up Centre"));
        CHECK(!parse_player("9999999999999999 Up Left") && !parse_player("864001 Up Left"));
        CHECK(parse_player("864000 Release Centre"));
    } else if (mode=="bad_key") {
        CHECK(!parse_player("") && !parse_player("12 Up") && !parse_player("5 Jump Right"));
        CHECK(!parse_player("8 Ctrl+Up Right Left") && !parse_player("8 Up Ri"));
        CHECK(!parse_player(std::string_view("8 Up Left\0junk",14)));
    } else if (mode=="order") {
        CHECK(parse_player("Num+")->action==DepotAction::load);
        CHECK(parse_player("Num-")->action==DepotAction::drop);
        CHECK(!parse_player("10 Num+ Left"));
    } else if (mode=="manual") {
        auto game=std::get<Delivery>(make(straight()));
        for (auto line:{"Num+","280 Ctrl+Up Centre","45 Up Left","50 Release Centre","300 Down Right"}) {
            const auto c=parse_player(line);
            CHECK(c);
            for (unsigned i=0;i<c->ticks;++i) game.step(c->action,c->pedal,c->turn);
            if (c->turn==Turn::left) CHECK(game.position()[1]>0 && game.state().cab.wheel>0);
        }
        CHECK(!game.finished() && game.state().drive.speed_m_s==0);
        CHECK(game.state().cab.wheel<0 && game.state().cargo>0 && !game.transaction_micro());
    } else CHECK(false);
}

// Batch modes serve the offline reference tests. One catalog read for a
// series of independent pedal tests. No state persists across trials.
void stops(const char* root) {
    auto dir=adapters::open_directory(std::filesystem::u8path(root));
    const auto* store=std::get_if<std::unique_ptr<ports::IReadStore>>(&dir);
    CHECK(store);
    auto data=assets::load_catalog(**store);
    const auto* catalog=std::get_if<assets::Catalog>(&data);
    CHECK(catalog && catalog->vehicles.size()>21);
    unsigned version,kg,speed,up,off,down,release;
    while (std::cin>>version) {
        CHECK(std::cin>>kg>>speed>>up>>off>>down>>release);
        CHECK((version==1 || version==2) && speed<=100000 && down>0);
        DriveReplay p;
        p.synthetic=false;
        p.keyboard=true;
        p.response=version==1 ? Keyboard::v1 : Keyboard::v2;
        p.tech_key=catalog->tech_key;
        p.slot=21;
        p.payload_kg=kg;
        p.speed_mm_s=static_cast<int>(speed);
        if (up) p.runs.push_back({up,{},DriveKey::up});
        if (off) p.runs.push_back({off,{},DriveKey::release});
        p.runs.push_back({down,{},DriveKey::down});
        if (release) p.runs.push_back({release,{},DriveKey::release});
        auto run=DriveSession::create(std::move(p),catalog->vehicles[21]);
        CHECK(run);
        double before=0;
        while (!run->done()) {
            CHECK(run->advance() && run->state().speed_m_s>=0);
            if (run->state().tick==up+off) before=run->state().position_m;
        }
        CHECK(run->state().speed_m_s==0);
        std::cout << std::setprecision(16) << before << ' ' << run->state().position_m << '\n';
    }
    CHECK(std::cin.eof());
}

void replay() {
    unsigned count=0;
    while (std::cin>>count) {
        TruckPose p;
        unsigned warm=0;
        CHECK(count>0 && count<=600 && (std::cin>>warm) && warm<count);
        for (unsigned i=0;i<count;++i) {
            if (i==warm) p.x=p.y=p.yaw=0;
            double ds;
            int k;
            CHECK((std::cin>>ds>>k) && k>=-1 && k<=1);
            CHECK(steer(p,k==1 ? Turn::left : k==-1 ? Turn::right : Turn::centre,ds));
        }
        std::cout << std::setprecision(12) << p.x << ' ' << p.y << ' ' << p.yaw << '\n';
    }
    CHECK(std::cin.eof());
}

void entries() {
    ReceivingArea a;
    CHECK(std::cin>>a.centre[0]>>a.centre[1]>>a.centre[2]>>a.c>>a.s>>a.half_x>>a.half_y>>a.half_z);
    unsigned count=0;
    while (std::cin>>count) {
        TruckPose p{},q{};
        int first=-1;
        CHECK(count>0 && count<10000);
        for (unsigned i=0;i<count;++i) {
            CHECK(std::cin>>q.x>>q.y>>q.z);
            if (first<0 && sim::crosses(a,i ? p : q,q)) first=static_cast<int>(i);
            p=q;
        }
        std::cout << first << '\n';
    }
    CHECK(std::cin.eof());
}
} // namespace

static bool run_case(std::string_view arg) {
    if (arg=="replay") replay();
    else if (arg=="entries") entries();
    else if (arg.substr(0,5)=="path.") path(arg.substr(5));
    else if (arg.substr(0,5)=="dock.") dock(arg.substr(5));
    else if (arg.substr(0,6)=="pedal.") pedal(arg.substr(6));
    else if (arg.substr(0,7)=="player.") player(arg.substr(7));
    else movement(arg);
    return true;
}

int main(int argc,char** argv) {
    if (argc==3 && std::string_view(argv[1])=="stops") {
        stops(argv[2]);
        return 0;
    }
    return atomic_main(argc,argv,run_case);
}
