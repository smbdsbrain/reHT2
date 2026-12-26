#include "loaded_stand.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/variants.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/session/freight_save.hpp>
#include <reht2/session/hud.hpp>
#include <algorithm>
#include <iostream>

namespace {
using namespace reht2;
using namespace model;
using namespace sim;
using namespace session;
using Name=std::string_view;
using R=HitchResult;
using A=DepotAction;
using K=DriveKey;
constexpr double pi=3.14159265358979323846;
bool near(double a,double b,double e=1e-7) { return std::abs(a-b)<e; }

using loaded_stand::Rig;

bool geometry(Name n) {
    Rig r;
    auto t=r.ready();
    auto q=t.pose();
    if (n=="wrong_tractor") { r.a.body=Body::truck; CHECK(!r.make()); }
    else if (n=="wrong_trailer") { r.b.trailer_type_raw=0; CHECK(!r.make()); }
    else if (n=="unknown_type") { r.b.trailer_type_raw=4; CHECK(!r.make()); }
    else if (n=="swapped_rig") { std::swap(r.front,r.rear); CHECK(!r.make()); }
    else if (n=="no_rear") { r.rear.supports=0; CHECK(!r.make()); }
    else if (n=="no_front") { r.front.supports=2; CHECK(!r.make()); }
    else if (n=="invalid_height") { r.rear.pin[2]=NAN; CHECK(!r.make()); }
    else if (n=="bad_geometry") { r.rear.pin[1]=-5; CHECK(!r.make()); }
    else if (n=="empty_mass") CHECK(t.combined().mass_kg==8000 && t.combined().brake_power_raw==60000);
    else if (n=="class") CHECK(t.combined().body==Body::truck && !t.combined().trailer_type_raw);
    else if (n=="capacity") CHECK(t.combined().capacity.kg==12500 && t.combined().capacity.m3==57.2);
    else if (n=="tanker") { r.b.trailer_type_raw=3; CHECK(r.ready().tanker() && !t.tanker()); }
    else if (n=="platform") { r.b.trailer_type_raw=2; CHECK(!r.ready().tanker()); }
    else if (n=="shift") { r.front.pin_shift=.8; CHECK(near(r.ready().pose().x,-6.8)); }
    else if (n=="right_axis") { r.front.saddle[0]=1; CHECK(near(r.ready().pose().y,-1)); }
    else if (n=="rotate") CHECK(near(t.aligned({1,3,0,pi/2}).y,-3) && near(t.aligned({1,3,0,pi/2}).x,1));
    else if (n=="zero_driver") CHECK(t.connect(0,{})==R::unavailable && !t.attached());
    else if (n=="missing") CHECK(r.make()->connect(1,{})==R::missing);
    else if (n=="nan_pose") { q.x=NAN; CHECK(!t.park(q) && t.connect(1,q)==R::unavailable); }
    else if (n=="distance_equal") CHECK(t.connect(1,{10})==R::connected);
    else if (n=="distance_over") CHECK(t.connect(1,{10.00001})==R::too_far && !t.attached());
    else if (n=="height_in_distance") CHECK(t.connect(1,{10,0,.001})==R::too_far);
    else if (n=="height_equal") {
        Coupling h{};
        h.pin.height=.3;
        CHECK(hitch_check(h,{},{} )==R::ready);
    } else if (n=="height_fail") {
        r.front.saddle[2]=.301;
        CHECK(r.ready().connect(1,{})==R::height);
    } else if (n=="direction_inside") CHECK(t.connect(1,{0,0,0,std::acos(.200001)})==R::connected);
    else if (n=="direction_outside") CHECK(t.connect(1,{0,0,0,-std::acos(.199999)})==R::direction);
    else if (n=="opposite") CHECK(t.connect(1,{0,0,0,pi})==R::direction);
    else if (n=="priority") {
        r.front.saddle[2]=1;
        CHECK(r.ready().connect(1,{14,0,0,pi})==R::too_far);
    } else if (n=="catalogue" || n=="bad_variant") {
        Variant car{},trailer{};
        car.kind=VehicleKind::tractor; trailer.kind=VehicleKind::semitrailer;
        car.trailers={42,46}; trailer.id=n=="catalogue" ? 46 : 44;
        CHECK(offered_together(car,trailer)==(n=="catalogue") && !offered_together(trailer,car));
    } else return false;
    return true;
}

bool motion(Name n) {
    Rig r;
    auto t=r.pair();
    TruckPose p;
    auto move=[&](double ds,double yaw) {
        p.yaw=std::remainder(p.yaw+yaw,2*pi);
        p.x+=ds*std::cos(p.yaw);
        p.y+=ds*std::sin(p.yaw);
        double speed=ds*hz;
        CHECK(t.step(p,speed,1,1000));
    };
    auto error=[&] {
        const auto a=hitch_point(p,t.link().saddle),b=hitch_point(t.pose(),t.link().pin);
        return std::hypot(a[0]-b[0],a[1]-b[1],a[2]-b[2]);
    };
    if (n=="search_free" || n=="search_nearest" || n=="search_tie" || n=="search_range") {
        std::vector<Train> yard{t,r.ready(),r.ready()};
        CHECK(yard[1].park({25}) && yard[2].park({n=="search_tie" ? 25. : 17.}));
        if (n=="search_free") CHECK(Train::nearest({},yard)!=&yard[0]);
        if (n=="search_nearest") CHECK(Train::nearest({},yard)==&yard[2]);
        if (n=="search_tie") CHECK(Train::nearest({},yard)==&yard[1]);
        if (n=="search_range") CHECK(!Train::nearest({-13},yard));
    } else if (n=="remove_empty") {
        t.disconnect(1,1);
        CHECK(!t.retire(1200*hz+1,{5001},false) && t.retire(1200*hz+2,{5001},false));
        CHECK(t.connect(2,p)==R::missing);
    } else if (n=="preserve_loaded") {
        t.disconnect(1,1);
        CHECK(!t.retire(1201*hz,{6000},true) && t.connect(2,p)==R::connected);
    } else if (n=="preserve_owned") {
        CHECK(!t.retire(1201*hz,{6000},false) && t.owner()==1);
    } else if (n=="owner") CHECK(t.owner()==1 && t.connect(2,p)==R::occupied && t.owner()==1);
    else if (n=="wrong_owner") CHECK(t.disconnect(2,42)==R::occupied && t.attached());
    else if (n=="release") CHECK(t.disconnect(1,1)==R::released && !t.attached() && t.disconnect(1,2)==R::missing);
    else if (n=="takeover") CHECK(t.disconnect(1,1)==R::released && t.connect(2,p)==R::connected && t.owner()==2);
    else if (n=="cannot_park_linked") CHECK(!t.park({16}) && t.attached());
    else if (n=="lamp") {
        CHECK(t.indicator(0)==1 && t.disconnect(1,7)==R::released && t.indicator(7)==2);
        CHECK(t.indicator(1207)==2 && !t.indicator(1208));
    } else if (n=="lamp_recouple") {
        t.disconnect(1,0);
        CHECK(t.connect(1,p)==R::connected && t.indicator(1)==1 && !t.released());
    } else if (n=="wait_time") CHECK(!remove_abandoned(1200*hz,5001,false) && remove_abandoned(1200*hz+1,5001,false));
    else if (n=="wait_range") CHECK(!remove_abandoned(1201*hz,5000,false) && remove_abandoned(1201*hz,5000.01,false));
    else if (n=="wait_freight") CHECK(!remove_abandoned(10000*hz,10000,true));
    else if (n=="saddle_empty") CHECK(t.mass(0).saddle==500 && t.mass(0).trailer==1500 && t.mass(0).tractor==6500);
    else if (n=="saddle_full") CHECK(t.mass(10000).saddle==3000 && t.mass(10000).total()==18000);
    else if (n=="saddle_loose") {
        t.disconnect(1,0);
        CHECK(!t.mass(2000).saddle && t.mass(2000).tractor==6000 && t.mass(2000).trailer==4000);
    } else if (n=="straight") {
        for (unsigned i=0;i<120;++i) move(.1,0);
        CHECK(error()<1.e-9 && near(t.speed(),12) && near(t.pose().x,6));
    } else if (n=="reverse") {
        for (unsigned i=0;i<120;++i) move(-.05,0);
        CHECK(error()<1.e-9 && near(t.speed(),-6) && near(t.pose().x,-12));
    } else if (n=="offtracking") {
        for (unsigned i=0;i<150;++i) move(.1,.01);
        const auto axle=hitch_point(t.pose(),{0,t.link().axle,0});
        CHECK(t.attached() && error()<1.e-9 && t.angle()>.3 && std::hypot(axle[0],axle[1]-10)<10);
    } else if (n=="straighten") {
        for (unsigned i=0;i<100;++i) move(.1,.01);
        for (unsigned i=0;i<650;++i) move(.1,0);
        CHECK(t.attached() && error()<1.e-9 && std::abs(t.angle())<.001);
    } else if (n=="seam") {
        for (unsigned i=0;i<700;++i) move(.1,.01);
        CHECK(t.attached() && error()<1.e-9 && std::abs(t.angle())<1.3);
    } else if (n=="jackknife") {
        for (unsigned i=0;i<600 && t.attached();++i) move(-.07,.007);
        CHECK(!t.attached() && t.last()==R::broken);
    } else if (n=="break_distance") { move(3.001,0); CHECK(!t.attached() && t.last()==R::broken); }
    else if (n=="break_equal") { move(3,0); CHECK(t.attached()); }
    else if (n=="break_pitch" || n=="break_roll") {
        double v=0;
        CHECK(t.step(p,v,1,0,nullptr,n=="break_pitch" ? .79 : 0,n=="break_roll" ? -.79 : 0) && !t.attached());
    } else if (n=="tilt_inside") {
        double v=0;
        CHECK(t.step(p,v,1,0,nullptr,.78,-.78) && t.attached());
    } else if (n=="free_roll") {
        move(.1,0); const auto x=t.pose().x;
        t.disconnect(1,1); move(0,0);
        CHECK(t.pose().x>x && t.speed()>0 && t.speed()<12);
    } else if (n=="free_stop") {
        move(.04,0); t.disconnect(1,1);
        for (unsigned i=0;i<120;++i) move(0,0);
        CHECK(!t.speed() && !t.attached());
    } else if (n=="wall" || n=="bridge") {
        const double z=n=="bridge" ? 5 : 0;
        Fences f;
        CHECK(f.build({{{-11.28,-4,z},{-11.28,4,z}}}));
        p.x=-.1;
        double v=-12;
        CHECK(t.step(p,v,1,0,&f) && error()<1.e-8);
        if (n=="wall") CHECK(t.contacts() && t.impact()>1 && !v && p.x>-.1);
        else CHECK(!t.contacts() && !t.impact() && v==-12);
    } else if (n=="nonfinite") {
        double v=0;
        CHECK(!t.step(p,v,1,NAN) && !t.step(p,v,1,0,nullptr,NAN));
    } else return false;
    return true;
}

void drive(Delivery& d,unsigned ticks,K key=K::up,Turn turn=Turn::centre) {
    for (unsigned i=0;i<ticks && !d.finished();++i) d.step(A::none,key,turn);
}
void finish(Delivery& d) {
    drive(d,9000);
    CHECK(d.success() && d.state().received==10625 && d.transaction_micro()>0);
}
bool driving(Name n) {
    Rig r;
    if (n=="keys") {
        CHECK(parse_player("T")->action==A::hitch && parse_player("X")->action==A::reverse);
        CHECK(!parse_player("1 T Centre") && !parse_player("XT") && !parse_player("T T"));
        return true;
    }
    const bool waiting=n.substr(0,5)=="take_";
    auto d=r.start(waiting,n=="take_back" || n=="take_far" ? 14 : 0);
    const auto& m=*d.manifest();
    if (waiting) {
        if (n=="take_first") {
            CHECK(d.waiting_for_tractor() && !d.carrying() && d.mass_kg()==6000);
            d.step(A::hitch,K::release);
            CHECK(d.carrying() && !d.waiting_for_tractor() && d.state().cargo==10625 && d.deadline()==14041);
        } else if (n=="take_far") {
            d.step(A::hitch,K::release);
            CHECK(d.waiting_for_tractor() && !d.carrying() && d.train()->last()==R::too_far);
        } else if (n=="take_timer") {
            drive(d,300,K::release);
            CHECK(m.now()==300 && d.waiting_for_tractor());
            d.step(A::hitch,K::release);
            CHECK(d.deadline()==14341 && m.cargo()[0].accepted==301 && d.state().cargo==10625);
        } else if (n=="take_back") {
            d.step(A::reverse,K::release);
            while (!d.finished() && d.state().tick<1200 && d.state().cab.x>-5) d.step(A::none,K::up);
            CHECK(!d.finished() && d.state().cab.x<=-5 && d.state().drive.speed_m_s<0);
            d.step(A::hitch,K::release);
            CHECK(d.carrying() && d.train()->attached() && !d.waiting_for_tractor());
        } else if (n=="take_deliver") {
            d.step(A::hitch,K::release); finish(d);
        } else return false;
        return true;
    }
    d.step(A::load,K::release);
    CHECK(d.state().cargo==10625 && d.mass_kg()==18625);
    auto toggle=[&] { d.step(A::hitch,K::release); };
    if (n=="loaded_turn") {
        drive(d,500,K::up,Turn::left);
        CHECK(d.train()->angle()>0 && d.train()->attached() && d.state().cab.y>0);
    } else if (n=="drop_mass") {
        toggle();
        CHECK(!d.carrying() && d.mass_kg()==6000 && !d.state().cargo && m.kilograms()==10625);
    } else if (n=="preserve_deadline") {
        toggle(); drive(d,301,K::release); toggle();
        CHECK(d.carrying() && d.deadline()==14040 && m.cargo()[0].accepted==0);
    } else if (n=="keep_damage") {
        CHECK(d.impact(20)); toggle();
        CHECK(!d.impact(30)); toggle(); CHECK(near(d.integrity(),.9));
    } else if (n=="free_hud") {
        toggle();
        CHECK(!dashboard(d).order && dashboard(d).hitch==2u);
    } else if (n=="loaded_hud") {
        const auto h=dashboard(d);
        CHECK(h.order && h.hitch==1u && h.order->capacity.m3==57.2 && near(h.order->load.kg,10625));
    } else if (n=="no_pay") {
        toggle(); drive(d,5400);
        CHECK(!d.finished() && d.state().cab.x>100 && !d.transaction_micro() && !d.state().received);
    } else if (n=="loose_expiry") {
        auto q=r.start(false,0,10);
        q.step(A::load); q.step(A::hitch,K::release); drive(q,1559,K::release);
        CHECK(q.finished() && !q.transaction_micro() && q.manifest()->receipts()[0].outcome==Outcome::abandoned);
    } else if (n=="loose_drop") {
        toggle(); d.step(A::drop,K::release);
        CHECK(!d.finished() && m.cargo().size()==1 && !d.transaction_micro());
    } else if (n=="late_rejoin") {
        toggle(); drive(d,1199);
        CHECK(d.state().cab.x-d.train()->pose().x>=HitchLimits::range); toggle();
        CHECK(!d.carrying() && d.train()->last()==R::missing && !d.state().cargo);
    } else if (n=="finish" || n=="rejoin_finish") {
        if (n=="rejoin_finish") { toggle(); drive(d,10,K::release); toggle(); }
        finish(d);
        CHECK(m.receipts().size()==1 && m.receipts().front().outcome==Outcome::delivered && d.mass_kg()==8000);
    } else if (n=="reverse_key") {
        d.step(A::reverse,K::release); drive(d,390);
        CHECK(d.reversing() && d.state().drive.speed_m_s<0 && d.state().drive.gear==0 && d.train()->speed()<0);
    } else if (n=="reverse_lockout") {
        drive(d,300); d.step(A::reverse,K::release);
        CHECK(!d.reversing() && d.events().back().name=="gear_refused");
    } else if (n=="reverse_brake") {
        d.step(A::reverse,K::release); drive(d,300); drive(d,360,K::down);
        CHECK(d.reversing() && !d.state().drive.speed_m_s);
        d.step(A::reverse,K::release); drive(d,300);
        CHECK(!d.reversing() && d.state().drive.speed_m_s>0 && d.train()->speed()>0);
    } else if (n=="reverse_steer") {
        d.step(A::reverse,K::release); drive(d,320,K::up,Turn::left);
        CHECK(d.state().cab.yaw<0 && d.train()->angle()<0);
    } else if (n=="moving_release") {
        drive(d,300); const auto x=d.train()->pose().x;
        toggle();
        CHECK(!d.carrying() && d.train()->pose().x>x && d.train()->speed()>0);
    } else return false;
    return true;
}

bool contact(Name n) {
    Rig r;
    auto t=r.pair();
    RunningGear gear;
    RoadFace tile{};
    tile.points={{{-16,-16,0},{32,-16,0},{-16,32,0}}};
    CHECK(gear.prepare(r.front,{}, {tile},false));
    gear.sample({},0);
    const auto a=t.mass(6000);
    if (n=="bad_share") return !gear.couple(r.rear,t.pose(),0,a.trailer,10,1.1);
    if (n=="bad_axle") return !gear.couple(r.front,t.pose(),0,a.trailer,10,.4);
    CHECK(gear.couple(r.rear,t.pose(),0,a.trailer,10,.4));
    ContactRequest q;
    q.mass=a.total(); q.speed=10; q.brake=14000;
    CHECK(gear.step(q,{}));
    const auto& front=gear.frame();
    const auto& rear=gear.trailer_frame();
    if (n=="rear_wheels") CHECK(rear.support==3 && rear.count==2 && rear.wheel[0].radians_s>0);
    else if (n=="seat_load") CHECK(near(front.wheel[2].load+front.wheel[3].load,50000));
    else if (n=="axle_load") CHECK(near(rear.wheel[0].load+rear.wheel[1].load,a.trailer*10));
    else if (n=="rear_brake") CHECK(near(rear.wheel[0].force,-2800) && near(front.acceleration,-1));
    else if (n=="no_rear_drive") {
        q.thrust=1200; q.brake=0;
        CHECK(gear.step(q,{}) && !rear.wheel[0].force && front.acceleration>0);
    } else if (n=="clear_axle") {
        gear.sample({},0); q.mass=6000;
        CHECK(gear.step(q,{}) && !rear.count);
    } else if (n=="wheel_session") {
        auto d=r.start();
        CHECK(d.enable_race({}, {}) && d.enable_wheels(r.front,{}, {tile},false));
        d.step(A::load); drive(d,60);
        CHECK(!d.finished() && d.wheels()->trailer_frame().support==3);
        d.step(A::hitch,K::release);
        CHECK(!d.wheels()->trailer_frame().count && !d.finished());
    } else return false;
    return true;
}

bool save(Name n) {
    Rig r;
    bool pre=n=="save_approach";
    auto d=r.start(pre);
    auto f=*FreightJournal::begin(d);
    auto input=[&](A a,K key=K::release,Turn turn=Turn::centre) {
        CHECK(f.append(a,key,turn));
        d.step(a,key,turn);
    };
    if (pre) input(A::reverse);
    else input(A::load);
    for (unsigned i=0;i<180;++i) input(A::none,K::up,Turn::left);
    if (n=="save_loose") input(A::hitch);
    if (n=="save_cycle") { input(A::hitch); input(A::hitch); }
    CHECK(!d.finished());
    auto bytes=f.save(d);
    CHECK(!bytes.empty());
    const auto file=FreightJournal::read({bytes.data(),bytes.size()});
    CHECK(file && file->matches(d) && !file->starts(r.start(!pre)));
    if (n=="save_table") {
        r.front.saddle[1]=-.2;
        CHECK(!file->starts(r.start()));
    } else if (n=="save_wrong_magic") {
        bytes[3]='J';
        CHECK(!valid_freight_save({bytes.data(),bytes.size()}));
    } else if (n=="save_approach" || n=="save_turn" || n=="save_loose" || n=="save_cycle") {
        auto e=r.start(pre);
        CHECK(file->starts(e));
        for (auto k:file->commands()) for (unsigned i=0;i<k.ticks;++i) e.step(k.action,k.pedal,k.turn);
        CHECK(file->matches(e) && f.save(e)==bytes);
        drive(d,100,K::down); drive(e,100,K::down);
        CHECK(d.train()->pose().x==e.train()->pose().x && d.train()->owner()==e.train()->owner() &&
              d.train()->angle()==e.train()->angle() && d.balance_micro()==e.balance_micro());
    } else return false;
    return true;
}

long long micro(double x) { return std::llround(x*1e6); }
int fleet(const char* root,const char* path) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto rigs=std::get<std::vector<WheelRig>>(assets::wheel_rigs(dir,c));
    auto bytes=adapters::read_file(std::filesystem::u8path(path),formats::variants_limit);
    auto variants=std::get<assets::Variants>(assets::load_variants(path,{bytes.data(),bytes.size()},c));
    using L=HitchLimits;
    std::cout<<"l "<<micro(L::range)<<' '<<micro(L::gap_squared)<<' '<<micro(L::height)<<' '
             <<micro(L::cosine)<<' '<<micro(L::separation)<<' '<<micro(L::yaw)<<' '<<micro(L::tilt)<<' '
             <<L::lamp_ms<<' '<<L::empty_seconds<<' '<<L::empty_metres<<'\n';
    for (const auto& a:variants) if (a.kind==VehicleKind::tractor)
        for (const auto& b:variants) if (b.kind==VehicleKind::semitrailer)
            std::cout<<"v "<<a.id<<' '<<b.id<<' '<<a.slot<<' '<<b.slot<<' '<<offered_together(a,b)<<'\n';
    for (const auto& a:c.vehicles) for (const auto& b:c.vehicles) {
        auto t=Train::make(a,b,rigs.at(a.slot),rigs.at(b.slot));
        const bool pair=a.slot>=c.bounds[1] && a.slot<c.bounds[2] && b.slot>=c.bounds[2];
        CHECK(t.has_value()==pair);
        if (!pair) continue;
        TruckPose cab{};
        const auto& h=t->link();
        CHECK(t->park(t->aligned(cab)));
        const auto status=t->connect(1,cab);
        const auto v=t->combined();
        std::cout<<"p "<<a.slot<<' '<<b.slot<<' '<<static_cast<unsigned>(status)<<' '
                 <<micro(h.saddle.forward)<<' '<<micro(h.pin.forward)<<' '<<micro(h.axle)<<' '
                 <<micro(h.saddle.height)<<' '<<micro(h.pin.height)<<' '<<t->tanker()<<' '
                 <<micro(v.capacity.m3)<<' '<<micro(v.capacity.kg)<<' '<<micro(v.mass_kg)<<' '<<micro(v.brake_power_raw);
        if (status==R::connected) {
            double speed=12;
            const auto payload=v.capacity.kg*.85;
            const auto mass=t->mass(payload);
            CHECK(near(mass.total(),v.mass_kg+payload));
            for (unsigned j=1;j<=120;++j) {
                cab.yaw+=.008; cab.x+=.1*std::cos(cab.yaw); cab.y+=.1*std::sin(cab.yaw);
                CHECK(t->step(cab,speed,j,payload) && t->attached());
                const auto p=hitch_point(cab,h.saddle),q=hitch_point(t->pose(),h.pin);
                CHECK(near(p[0],q[0]) && near(p[1],q[1]) && near(p[2],q[2]));
            }
            std::cout<<' '<<micro(mass.saddle)<<' '<<micro(t->angle())<<' '<<micro(t->pose().x)<<' '<<micro(t->pose().y);
            CHECK(t->disconnect(1,121)==R::released && t->connect(2,cab)==R::connected);
        }
        std::cout<<'\n';
    }
    return 0;
}

bool run(Name n) {
    if (n.substr(0,5)=="save_") return save(n);
    return geometry(n) || motion(n) || driving(n) || contact(n);
}
} // namespace
int main(int argc,char** argv) {
    if (argc==4 && Name{argv[1]}=="--fleet") return fleet(argv[2],argv[3]);
    return atomic_main(argc,argv,run);
}
