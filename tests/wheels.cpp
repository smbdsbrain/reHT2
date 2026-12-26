#include "service_stand.hpp"
#include <reht2/adapters/directory.hpp>
#include <reht2/adapters/output.hpp>
#include <reht2/assets/wheels.hpp>
#include <reht2/formats/wheels.hpp>
#include <reht2/sim/freight.hpp>
#include <reht2/sim/wheels.hpp>
#include <algorithm>
#include <iostream>

namespace {
using namespace service_stand;
using namespace reht2;
using namespace model;
using namespace sim;
using service_stand::Stand;
using Name=std::string_view;
constexpr auto nan_value=std::numeric_limits<double>::quiet_NaN();

bool near(double a,double b) { return std::abs(a-b)<1.e-6; }
WheelRig fixture(unsigned n=4,unsigned extras=0) {
    WheelRig r;
    r.empty_kg=1000;
    CHECK(n<=8 && extras<=8-n);
    r.count=n+extras;
    r.supports=n;
    for (unsigned i=0;i<r.count;++i) {
        const double y=n==2 ? -1. : i<2 ? 1. : n==4 ? -1. : i<4 ? -.5 : -1.5;
        r.mounts.at(i)={i%2 ? 1. : -1.,y,0,.5,.3,i<n,i<2,i<n};
    }
    return r;
}
Grip table() {
    Grip t;
    for (auto& row:t.limit) row.fill(.5f);
    t.longitudinal.fill(.125f);
    t.transverse.fill(.0625f);
    return t;
}
struct Car {
    WheelRig rig=fixture();
    Grip grip=table();
    ContactRequest c;
    Patch patch;
    BodyMotion m;
    Car() {
        c.mass=1000;
        c.speed=10;
        patch.fill(Support{{1},0});
    }
    auto try_step(TimeProfile t={}) { return resolve_wheels(rig,grip,patch,c,m,t); }
    WheelFrame step(TimeProfile t={}) {
        auto f=try_step(t);
        CHECK(f);
        return *f;
    }
};
RoadFace tile(float z=0,unsigned kind=1) {
    RoadFace f{};
    f.points={{{-16,-16,z},{32,-16,z},{-16,32,z}}};
    f.material.kind=kind;
    return f;
}

bool grid(Name n) {
    if (n.size()!=9 || n.substr(0,5)!="grip_" || n[6]!='_') return false;
    const unsigned i=static_cast<unsigned>(n[5]-'0');
    const unsigned k=static_cast<unsigned>((n[7]-'0')*10+n[8]-'0');
    if (i>=6 || k>=14) return false;
    Grip g;
    g.limit[i][k]=.875f;
    g.longitudinal[k]=.125f;
    g.transverse[k]=.25f;
    const auto value=surface(g,Tyre(i/2),Ground{k,false,i%2==1},1,-3,-4);
    CHECK(value && value->row==i);
    CHECK(near(value->friction,1.4*(k ? .875 : i%2 ? .3 : .5)));
    CHECK(near(value->roughness,k ? 1.375 : .01));
    return true;
}
bool materials(Name n) {
    Grip g=table();
    auto s=[&](Ground ground,Tyre type=Tyre::standard,double life=1.) {
        return surface(g,type,ground,life,4,0);
    };
    if (n=="worn_standard") CHECK(near(s({1},Tyre::standard,0)->friction,.42));
    else if (n=="worn_road") CHECK(near(s({1},Tyre::road,0)->friction,.56));
    else if (n=="worn_dirt") CHECK(near(s({1},Tyre::dirt,.5)->friction,.63));
    else if (n=="bad_wear") CHECK(!s({1},Tyre::road,1.01) && !s({1},Tyre::dirt,-.1));
    else if (n=="bad_ground") CHECK(!s({14}));
    else if (n=="bad_tyre") CHECK(!s({1},Tyre(3)));
    else if (n=="bad_limit") { g.limit[0][1]=-1; CHECK(!s({1})); }
    else if (n=="bad_work") CHECK(!s({1,true,true,1,nan_value}));
    else if (n=="custom_dry") CHECK(near(s({1,true,false,.8,.2})->friction,1.12));
    else if (n=="custom_work") CHECK(near(s({3,true,true,.8,.2})->roughness,.2));
    else if (n=="custom_wet") {
        for (unsigned k=1;k<=13;++k)
            CHECK(near(s({k,true,true,.8,.2})->friction,k==1 || k==5 || k==8 ? .672 : 1.12));
    } else return false;
    return true;
}
bool road(Name n) {
    Pavement p;
    auto f=tile();
    if (n=="tile_empty") CHECK(!p.build({}));
    else if (n=="tile_huge") { f.points[0][0]=20000; CHECK(!p.build({f})); }
    else if (n=="tile_bad") CHECK(!p.build({tile(1,14)}) && p.build({f}));
    else if (n=="tile_twice") CHECK(p.build({f}) && !p.build({tile(1)}));
    else if (n=="tile_flat") { f.points[0]=f.points[1]; CHECK(p.build({f}) && !p.at(0,0,0)); }
    else if (n=="tile_slope") { f.points[1][2]=3; CHECK(p.build({f}) && near(p.at(0,0,0)->height,1)); }
    else if (n=="tile_reverse") { std::swap(f.points[1],f.points[2]); CHECK(p.build({f}) && p.at(0,0,0)); }
    else if (n=="tile_negative") CHECK(p.build({f}) && p.at(-15,-15,0) && !p.at(-16.01,-16,0));
    else if (n=="tile_edge") CHECK(p.build({f}) && p.at(8,8,0) && !p.at(8.1,8,0));
    else if (n=="tile_height") CHECK(p.build({f}) && !p.at(0,0,6) && p.at(0,0,-5.99));
    else if (n=="tile_layers") CHECK(p.build({f,tile(4,3)}) && p.at(0,0,3)->ground.kind==3 && p.at(0,0,1)->ground.kind==1);
    else if (n=="tile_nan") CHECK(p.build({f}) && !p.at(nan_value,0,0));
    else if (n.substr(0,5)=="gear_") {
        Car a;
        RunningGear run;
        if (n=="gear_trailer") CHECK(!run.prepare(fixture(2),a.grip,{f},false));
        else {
            auto g=a.grip;
            g.limit[1][1]=.25f;
            CHECK(run.prepare(a.rig,g,{f},n=="gear_wet"));
            TruckPose pose;
            if (n=="gear_seam") pose.x=100;
            else if (n=="gear_yaw") { pose.x=16; pose.yaw=1.57079632679; }
            else if (n=="gear_four") pose.x=16;
            else if (n=="gear_steer") pose.wheel=.5;
            else if (n!="gear_wet") return false;
            run.sample(pose,0);
            CHECK(run.step(a.c,{}));
            const auto& w=run.frame();
            CHECK(w.support==15);
            if (n=="gear_seam") CHECK(w.missing==15 && w.wheel[0].kind==0);
            if (n=="gear_yaw") CHECK(w.missing==2);
            if (n=="gear_four") CHECK(w.missing==1);
            if (n=="gear_wet") CHECK(near(w.lateral,3.5));
            if (n=="gear_steer") CHECK(w.rolling>a.step().rolling);
        }
    } else return false;
    return true;
}
bool vertical(Name n) {
    Car a;
    if (n=="static_four") CHECK(a.step().support==15 && near(a.m.lift,0));
    else if (n=="static_six") { a.rig=fixture(6); CHECK(near(a.step().wheel[5].load,1250)); }
    else if (n=="static_trailer") { a.rig=fixture(2,4); CHECK(near(a.step().wheel[1].load,5000)); }
    else if (n=="extra_rotation") { a.rig=fixture(4,4); auto w=a.step().wheel[7]; CHECK(!w.supported && w.angle>0 && w.load==0); }
    else if (n=="payload") { a.c.mass=2000; auto f=a.step(); CHECK(near(f.wheel[0].load,2500) && near(f.wheel[2].load,7500)); }
    else if (n=="tandem") { a.c.mass=2000; a.rig=fixture(6); CHECK(near(a.step().wheel[5].load,3750)); }
    else if (n=="long_nose") { a.rig.mounts[0].forward=3; CHECK(near(a.step().wheel[0].load,1250)); }
    else if (n=="rest_length") CHECK(near(a.step().wheel[0].compression,.175));
    else if (n=="compressed") { a.patch[0]->height=.1; CHECK(a.step().wheel[0].load>2500 && a.m.rise>0 && a.m.nod>0 && a.m.rock<0); }
    else if (n=="bottom") { a.patch[1]->height=5; CHECK(near(a.step().wheel[1].compression,.4)); }
    else if (n=="rebound") { a.m.rise=1; CHECK(a.step().wheel[0].load<2500); }
    else if (n=="damper") { a.m.rise=-1; CHECK(a.step().wheel[0].load>2500); }
    else if (n=="pit") { a.patch[0]->height=-.2; CHECK(a.step().support==14 && a.m.rise<0); }
    else if (n=="free_fall") { a.patch.fill({}); CHECK(!a.step().support && near(a.m.rise,-10./120)); }
    else if (n=="dropped") { a.m.lift=.4; CHECK(!a.step().support); for (int i=0;i<40;++i) a.step(); CHECK(a.step().support==15); }
    else if (n=="settle") { a.m.lift=.1; for (int i=0;i<360;++i) a.step(); CHECK(std::abs(a.m.lift)<1.e-4); }
    else if (n=="axle_bump") {
        a.rig=fixture(6);
        for (unsigned i=0;i<6;i+=2) {
            for (double z:{.15,-.3,0.}) {
                a.patch[i]->height=a.patch[i+1]->height=z;
                auto w=a.step().wheel[i];
                CHECK((z>=0)==w.supported && w.load>=0);
            }
        }
    } else return false;
    return true;
}
bool traction(Name n) {
    Car a;
    if (n=="air_spin" || n=="air_stop") {
        a.step();
        a.patch[0].reset();
        a.c.speed=8;
        a.c.brake=n=="air_stop" ? 1 : 0;
        auto f=a.step();
        CHECK(f.wheel[0].radians_s==(a.c.brake ? 0 : 20) && f.wheel[1].radians_s==16);
        a.patch[0]=Support{{1},0};
        CHECK(a.step().wheel[0].radians_s==16);
    } else if (n=="steer_left" || n=="steer_right" || n=="steer_fixed") {
        a.c.steer=n=="steer_right" ? -.3 : .3;
        if (n=="steer_fixed") a.rig=fixture(4,4);
        auto f=a.step();
        CHECK(f.wheel[0].steer==a.c.steer && f.wheel[1].steer==a.c.steer);
        for (unsigned j=2;j<f.count;++j) CHECK(!f.wheel[j].steer);
    } else if (n=="engine_lock") { a.c.thrust=-15000; CHECK(a.step().locked==15); }
    else if (n=="brake_at_rest") { a.c.speed=0; a.c.brake=10000; auto f=a.step(); CHECK(!f.locked && !f.spinning); }
    else if (n=="idle_drive") { a.rig.mounts[0].driven=false; a.c.thrust=0; CHECK(!a.step().acceleration); }
    else if (n=="coast") { auto f=a.step(); CHECK(f.rolling>0 && f.acceleration==0 && near(f.lateral,7)); }
    else if (n=="still") { a.c.speed=0; CHECK(a.step().rolling==0); }
    else if (n=="lock") { a.c.brake=10000; auto f=a.step(); CHECK(f.locked==15 && !f.lateral && !f.wheel[0].radians_s); }
    else if (n=="lock_threshold") { a.c.brake=10000; a.c.speed=1; CHECK(!a.step().locked); }
    else if (n=="abs") { a.c.brake=10000; a.c.assist=true; auto f=a.step(); CHECK(f.abs==15 && !f.locked && near(f.acceleration,-6.3) && f.lateral>0); }
    else if (n=="spin") { a.c.thrust=10000; auto f=a.step(); CHECK(f.spinning==15 && near(f.lateral,.7) && f.wheel[0].radians_s>20); }
    else if (n=="traction") { a.c.thrust=10000; a.c.assist=true; auto f=a.step(); CHECK(f.traction==15 && near(f.acceleration,5.67) && !f.spinning); }
    else if (n=="partial_abs") { a.c.brake=5000; a.c.assist=true; CHECK(!a.step().abs); }
    else if (n=="reverse_spin") { a.c.speed=-10; a.c.thrust=10000; CHECK(a.step().wheel[1].radians_s< -20); }
    else if (n=="braking_pitch") { a.c.brake=4000; a.step(); auto f=a.step(); CHECK(a.m.pitch<0 && f.wheel[0].load>f.wheel[3].load); }
    else if (n=="reverse_pitch") { a.c.speed=-10; a.c.brake=4000; a.step(); CHECK(a.m.pitch>0); }
    else if (n=="corner") { a.c.yaw_rate=.25; a.step(); auto f=a.step(); CHECK(a.m.roll<0 && f.wheel[1].load>f.wheel[0].load); }
    else if (n=="inside") { a.c.yaw_rate=.2; auto f=a.step(); CHECK(near(f.wheel[1].radians_s-f.wheel[0].radians_s,.8)); }
    else if (n=="rear_drive") {
        a.rig.mounts[0].driven=a.rig.mounts[1].driven=false;
        a.c.thrust=6000; auto f=a.step();
        CHECK(f.spinning==12 && !f.wheel[1].force && near(f.acceleration,3.5));
    } else if (n=="front_brake") {
        a.rig.mounts[2].braked=a.rig.mounts[3].braked=false;
        a.c.brake=4000;
        CHECK(a.step().locked==3);
    } else if (n=="zero_friction") {
        a.grip.limit[0][1]=0;
        a.c.thrust=4000; auto f=a.step();
        CHECK(!f.acceleration && !f.lateral && f.spinning==15);
    } else if (n=="half_wet" || n=="half_abs" || n=="half_thrust") {
        a.patch[0]->ground.wet=true;
        a.grip.limit[1][1]=.125f;
        a.c.yaw_rate=.2;
        if (n=="half_thrust") {
            a.c.thrust=3500; auto f=a.step();
            CHECK(near(f.wheel[0].force*4,f.wheel[1].force));
        } else {
            a.c.assist=n=="half_abs";
            a.c.brake=4000; auto f=a.step();
            CHECK(a.c.assist ? f.abs==1 && f.wheel[0].side>0 : f.locked==1 && !f.wheel[0].side);
        }
    } else if (n=="angle") { for (int i=0;i<60;++i) a.step(); CHECK(near(a.m.rotation[0],std::remainder(10.,6.283185307))); }
    else if (n=="step_rate") CHECK(near(a.step({1,240}).wheel[0].angle,20./240));
    else if (n=="speed_wear") { a.c.wear_left=0; a.c.brake=5000; CHECK(a.step().locked==15); }
    else if (n=="stop_loaded" || n=="stop_empty") {
        a.c.mass=n=="stop_loaded" ? 2000 : 1000;
        a.c.brake=4000;
        double distance=0;
        for (int i=0;i<650 && a.c.speed>0;++i) {
            const auto f=a.step();
            distance+=a.c.speed/120;
            a.c.speed=std::max(0.,a.c.speed+f.acceleration/120);
        }
        CHECK(a.c.speed==0 && std::abs(distance-12.5*a.c.mass/1000)<.1);
    } else return false;
    return true;
}
bool reject(Name n) {
    Car a;
    if (n=="bad_axle") a.rig.supports=3;
    else if (n=="bad_count") a.rig.count=9;
    else if (n=="bad_forward") a.rig.mounts[0].forward=-2;
    else if (n=="bad_radius") a.rig.mounts[0].radius=0;
    else if (n=="bad_travel") a.rig.mounts[0].travel=0;
    else if (n=="bad_mass") a.c.mass=800;
    else if (n=="bad_speed") a.c.speed=nan_value;
    else if (n=="bad_brake") a.c.brake=-1;
    else if (n=="bad_height") a.patch[3]->height=nan_value;
    else if (n=="bad_lift") { a.patch.fill({}); a.m.lift=nan_value; }
    else if (n=="bad_angle") a.m.rotation[3]=nan_value;
    else if (n=="bad_rate") { CHECK(!a.try_step({1,100})); return true; }
    else return false;
    CHECK(!a.try_step() && !a.m.rotation[0] && !a.m.pitch);
    return true;
}

bool profile(Name n) {
    if (n.substr(0,5)!="file_") return false;
    ports::ByteBuffer b(formats::grip_size,0);
    b[0]='R'; b[1]='H'; b[2]='T'; b[3]='G'; b[4]=1;
    b[10]=128; b[11]=63;
    if (n=="file_short") b.pop_back();
    else if (n=="file_tail") b.push_back(0);
    else if (n=="file_magic") b[1]=0;
    else if (n=="file_version") ++b[4];
    else if (n=="file_nan") { b[10]=255; b[11]=127; }
    else if (n=="file_range") b[11]=70;
    else if (n=="file_negative") b[11]=191;
    else if (n=="file_scene") { CHECK(std::holds_alternative<base::Diagnostic>(formats::wheel_frames("b",{b.data(),b.size()}))); return true; }
    else if (n=="file_tech") { CHECK(std::holds_alternative<base::Diagnostic>(formats::chassis("t",{b.data(),b.size()}))); return true; }
    else if (n!="file_ok") return false;
    auto r=assets::grip_table("g",{b.data(),b.size()});
    if (n=="file_ok") CHECK(std::get<Grip>(r).longitudinal[0]==1);
    else CHECK(std::holds_alternative<base::Diagnostic>(r));
    return true;
}
bool options(Name n) {
    constexpr unsigned frame=button(Part::frame),spring=button(Part::suspension);
    if (n=="impact_floor") CHECK(!Equipment{}.cab_damage(2));
    else if (n=="impact_peak") CHECK(near(Equipment{}.cab_damage(12),4.4));
    else if (n=="impact_frame") CHECK(near(Equipment::from_buttons(frame)->cab_damage(40),4.4));
    else if (n=="impact_combined") CHECK(near(Equipment::from_buttons(frame|spring)->cargo_impulse(40),3.6));
    else if (n=="install_abs") { Stand b; b.buy(12); CHECK(b.u.load(0).assist); }
    else if (n=="tyre_switch") {
        Stand b; b.buy(9); CHECK(b.u.load(0).tyres==Tyre::road);
        Stand next(.5,rich,b.u.equipment().buttons());
        next.buy(10); CHECK(next.u.load(0).tyres==Tyre::dirt);
    } else if (n=="brake_floor" || n=="ventilation") {
        Stand b;
        if (n=="ventilation") b.buy(1);
        b.worn(C::full);
        CHECK(near(b.u.load(0).brake_health,n=="ventilation" ? .5 : .1));
    } else if (n=="crash_plain" || n=="crash_frame" || n=="crash_spring" || n=="crash_both") {
        const bool strong=n=="crash_frame" || n=="crash_both",soft=n=="crash_spring" || n=="crash_both";
        auto g=trip();
        CHECK(g.enable_race({{{10,-20,0},{10,20,0}}},{}));
        CHECK(g.enable_fuel(1,*Equipment::from_buttons((strong ? frame : 0u)|(soft ? spring : 0u))));
        g.step(DepotAction::load);
        while (!g.finished() && g.state().tick<2000 && !g.race()->damage_speed()) g.step(DepotAction::none,DriveKey::up);
        const auto dv=g.race()->damage_speed();
        CHECK(dv>2 && (g.vehicle_use()->condition().damage_ppb[0]>0)==(dv*(strong ? .3 : 1.)>2.));
        CHECK(g.integrity()==after_impact(1,g.shipment().resistance,dv*(strong ? .3 : 1.)*(soft ? .3 : 1.)));
    } else return false;
    return true;
}

bool run(Name n) {
    return grid(n) || materials(n) || road(n) || vertical(n) || traction(n) || reject(n) || profile(n) || options(n);
}
// Keep parsing and force integration in one process. Python reconstructs
// the expected geometry from an independent scan of the source records.
int scan(const char* root,const char* path) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto vehicles=assets::load_catalog(dir);
    auto rigs=assets::wheel_rigs(dir,std::get<assets::Catalog>(vehicles));
    const auto b=adapters::read_file(std::filesystem::u8path(path),formats::grip_size);
    const auto g=std::get<Grip>(assets::grip_table(path,{b.data(),b.size()}));
    for (unsigned i=0;i<6;++i) for (unsigned k=0;k<14;++k) {
        const auto v=surface(g,Tyre(i/2),Ground{k,false,i%2==1},1.,-3,4);
        CHECK(v && v->row==i);
        std::cout<<"G "<<i<<' '<<k<<' '<<std::llround(v->friction*1e6)<<' '<<std::llround(v->roughness*1e6)<<'\n';
    }
    for (const auto& r:std::get<std::vector<WheelRig>>(rigs)) {
        Car a;
        a.rig=r;
        a.grip=g;
        a.c.mass=r.empty_kg;
        a.c.brake=a.c.mass*.5;
        auto flat=a.step();
        Car loaded=a;
        loaded.m={};
        loaded.c.mass*=1.5;
        // A trailer has no player steering input of its own.
        loaded.c.steer=r.supports==2 ? 0. : .15;
        loaded.c.thrust=loaded.c.mass;
        loaded.c.brake=0;
        const auto turn=loaded.step();
        CHECK(turn.support==flat.support);
        CHECK(flat.support==(1u<<r.supports)-1 && flat.count==r.count);
        for (unsigned i=0;i<r.count;++i) {
            const auto& w=r.mounts[i];
            const auto& t=flat.wheel[i];
            CHECK(!t.locked && near(t.radians_s,10./w.radius) && near(t.angle,t.radians_s/120));
            const auto& u=turn.wheel[i];
            CHECK(u.steer==(w.steered ? loaded.c.steer : 0.) && (u.force>0)==w.driven);
            if (i<r.supports) {
                CHECK((r.supports>2 && i<2) ? near(u.load,t.load) : u.load>t.load);
                auto car=a;
                car.m={};
                car.patch[i]->height=.01;
                CHECK(car.step().wheel[i].load>t.load);
                car.m={};
                car.patch[i].reset();
                CHECK(car.step().support==(flat.support^(1u<<i)));
            } else CHECK(t.load==0 && t.force==0 && !t.supported);
            std::cout<<"W "<<r.slot<<' '<<i<<' '<<r.supports<<' '<<r.count<<' '<<w.driven<<' '<<w.steered<<' '<<w.braked;
            for (double z:{w.right,w.forward,w.up,w.radius,w.travel,t.radians_s}) std::cout<<' '<<std::llround(z*1e6);
            std::cout<<' '<<std::llround(t.load)<<' '<<std::llround(t.force)<<'\n';
        }
    }
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==4 && Name{argv[1]}=="--scan") return scan(argv[2],argv[3]);
    return atomic_main(argc,argv,run);
}
