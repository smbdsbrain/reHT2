#include "dispatch_stand.hpp"
#include <reht2/assets/oil.hpp>
#include "../apps/finds.hpp"
#include <reht2/sim/roadside.hpp>
#include <iomanip>
#include <map>

namespace {
using namespace dispatch_stand;
using K=FindKind;
using P=PadKind;
constexpr auto nan_value=std::numeric_limits<double>::quiet_NaN();
constexpr auto last_tick=std::numeric_limits<std::uint64_t>::max();

std::vector<StandPoint> points(unsigned count=24) {
    std::vector<StandPoint> out;
    for (unsigned j=0;j<4;++j) for (unsigned i=0;i<count;++i) {
        const auto id=static_cast<unsigned>(out.size());
        out.push_back({id,P(j),{10.*id,20.,3.,1.},"road"});
    }
    return out;
}
Fleet trailers() {
    auto f=fleet(2);
    for (auto& v:f) v.kind=VehicleKind::semitrailer;
    f[1].tanker=true;
    return f;
}
std::vector<Product> catalog() {
    auto liquid=item,bad=item;
    liquid.id=1; liquid.fuel=true; liquid.key="OIL";
    bad.id=2; bad.illegal=true;
    return {item,liquid,bad};
}
unsigned count(const Roadside& a,K kind) {
    return static_cast<unsigned>(std::count_if(a.objects().begin(),a.objects().end(),[=](auto& f){return f.kind==kind;}));
}
bool pads(Name n) {
    auto v=points(n=="sparse" ? 1 : 50);
    auto f=trailers();
    if (n=="near_buyer" || n=="no_buyer" || n=="other_buyer" || n=="no_town") {
        const auto dry=n=="no_town";
        for (auto& car:f) car.tanker=!dry;
        const auto want=n=="other_buyer" ? 15u : 28u;
        const auto mask=n=="no_buyer" || dry ? ~0u : ~(1u<<want);
        auto b=Roadside::create({{0,P::road,{},"fuel",mask}},f,catalog(),7,0).value();
        if (n=="no_buyer" || dry) return b.objects().empty();
        return b.objects().size()==1 && b.objects().front().target==want;
    }
    auto g=catalog();
    auto t=std::uint64_t{12};
    if (n=="nostock") f.clear();
    if (n=="no_dry") f[0].tanker=true;
    if (n=="no_liquid") f.pop_back();
    if (n=="no_legal") for (auto& p:g) p.illegal=true;
    bool bad=true;
    if (n=="duplicate") v[0].node=1;
    else if (n=="past_edge") v[0].node=1000;
    else if (n=="empty_name") v[0].room.clear();
    else if (n=="type") v[0].type=P(4);
    else if (n=="inf") v[0].pose.z=1.e7;
    else if (n=="nan") v[0].pose.x=nan_value;
    else if (n=="yaw") v[0].pose.yaw=-6;
    else if (n=="overflow") t=last_tick;
    else if (n=="zero") f[1].id=0;
    else if (n=="finite") g[0].id=3;
    else bad=false;
    if (n=="last") v[0].node=999;
    auto y=Roadside::create(v,f,g,41,t);
    if (bad) return !y;
    CHECK(y);
    if (n=="last") return y->sites()[0].node==999;
    if (n=="layout") return count(*y,K::empty)==28 && count(*y,K::loaded)==10 &&
        count(*y,K::parked)==40 && count(*y,K::marker)==10 && count(*y,K::crate)==10 && y->revisions()==98;
    if (n=="nostock") return y->objects().size()==60;
    if (n=="sparse") return y->objects().size()==4;
    if (n=="no_legal") return !count(*y,K::crate) && !count(*y,K::loaded);
    if (n=="unknown") return !*Roadside::visual(58) && Name(Roadside::name(K(5)))=="unknown";
    if (n=="seed" || n=="change") {
        auto other=Roadside::create(v,f,g,n=="seed" ? 41 : 42,t).value();
        bool eq=y->objects().size()==other.objects().size();
        for (auto& o:y->objects()) {
            auto* p=other.find(o.serial);
            eq=eq && p && p->node==o.node && p->target==o.target && p->model==o.model;
        }
        return eq==(n=="seed");
    }
    std::set<unsigned> ids,nodes,seen;
    for (const auto& o:y->objects()) {
        if (n=="no_dry" && o.trailer()) CHECK(f[o.model].tanker);
        if (n=="no_liquid" && o.trailer()) CHECK(!o.model);
        if (n=="distinct") CHECK(nodes.insert(o.node).second);
        if (n=="serial") CHECK(o.serial && ids.insert(o.serial).second && y->find(o.serial)==&o);
        if (n=="later") CHECK(o.since==12 && y->now()==12);
        if (n=="roles") CHECK(Roadside::fits(v[o.node].type,o.kind) && o.pose.x==10.*o.node && o.pose.yaw==1.);
        if (n=="target" && o.cargo()) CHECK(o.goods ? fuel_target(o.target) : o.target<freight_towns);
        if (n=="legal" && o.cargo()) CHECK(!g[o.goods].illegal);
        if (n=="fuel" && o.kind==K::loaded) CHECK(o.model==o.goods);
        if (n=="weights" && o.kind==K::parked) { CHECK(o.model<56); seen.insert(o.model); }
    }
    return n=="weights" ? seen.size()>14 : n=="serial" || n=="distinct" || n=="roles" || n=="no_dry" ||
        n=="no_liquid" || n=="fuel" || n=="target" || n=="later" || n=="legal";
}

Roadside small(P type=P::base) {
    return Roadside::create({{0,type,{},"yard"}},trailers(),catalog(),1,0).value();
}
bool near(Name n) {
    auto y=small();
    const auto f=y.objects().front();
    auto other=f;
    ++other.serial;
    if (n=="marker") return !small(P::hidden).take(241000,{});
    if (n=="park") { auto park=small(P::parking); return !park.take(park.objects().front().serial,{}); }
    if (n=="trailer") return y.near({},true,30)==y.find(f.serial);
    if (n=="side") return !y.near({0,30,0},true,HitchLimits::range);
    if (n=="height") return y.take(f.serial,{0,0,29.99});
    if (n=="same") return !y.near({},false,30);
    if (n=="expired") return !y.near({},true,-1);
    if (n=="before") return !y.near({nan_value,0,0},true,30);
    if (n=="zero") return !y.near({},true,0);
    if (n=="inf") return !y.near({},true,nan_value);
    if (n=="empty") return !Roadside::create({},trailers(),goods,1,1)->near({},true,20);
    if (n=="occupied") return !y.release(f,{});
    if (n=="own") return y.take(f.serial,{}) && y.removed()==1;
    if (n=="unknown") return !y.take(90,{});
    if (n=="remote") return !y.take(f.serial,{31,0,0});
    if (n=="closer" || n=="tie" || n=="vertical" || n=="wrong") {
        CHECK(y.release(other,{10,0,0}));
        if (n=="wrong") return !y.take(f.serial,{9,0,0}) && y.objects().size()==2;
        if (n=="tie") return y.near({5,0,0},true,60)->serial==f.serial;
        if (n=="vertical") return !y.near({8,0,30},true,30);
        return y.take(other.serial,{9,0,0});
    }
    auto crates=Roadside::create(points(),{},goods,13,0).value();
    auto c=*crates.find(231000);
    auto p=c.point();
    if (n=="inside") p[1]+=19.999;
    if (n=="edge") p[1]+=20;
    if (n=="outside") p[1]+=20.001;
    if (n=="above") p[2]+=19;
    if (n=="above_edge") p[2]+=20;
    if (n=="repeat" || n=="spent") {
        CHECK(crates.take(c.serial,p));
        return n=="repeat" ? !crates.take(c.serial,p) : !crates.find(c.serial) && count(crates,K::crate)==9;
    }
    return crates.take(c.serial,p)==(n=="inside" || n=="above");
}
bool life(Name n) {
    auto a=small();
    const auto f=a.objects().front();
    const auto tick=Roadside::period;
    if (n=="first") return a.advance(0,{}) && !a.removed();
    if (n=="clock") return a.advance(13,{}) && a.now()==13;
    if (n=="back") return a.advance(10,{}) && !a.advance(9,{}) && a.now()==10;
    if (n=="overflow") return !a.advance(last_tick,{});
    if (n=="wrong") return !a.advance(1,{0,nan_value,0}) && a.now()==0;
    if (n=="age" || n=="live" || n=="parked" || n=="expired" || n=="nearby") {
        auto b=small(P::parking);
        auto id=b.objects()[0].serial;
        auto at=n=="age" ? 900u : 910u;
        auto away=n=="live" ? 2000. : n=="nearby" ? 100. : 2000.1;
        CHECK(b.advance(at*hz,{away,0,0}));
        if (n=="parked") return b.revisions()==2 && b.objects().size()==1;
        if (n=="expired") return !b.find(id) && b.removed()==1;
        return b.find(id) && !b.removed();
    }
    if (n=="permanent") return a.advance(5000*hz,{9000,0,0}) && a.find(f.serial);
    CHECK(a.take(f.serial,{}));
    if (n=="immediate") return a.advance(tick-1,{1000,0,0}) && a.objects().empty();
    if (n=="protected") return a.advance(tick,{719.99,0,0}) && a.objects().empty();
    if (n=="vacant" || n=="refill" || n=="repeat" || n=="unique") {
        CHECK(a.advance(tick,{720,0,0}));
        if (n=="vacant") return a.objects().size()==1;
        if (n=="refill") return a.objects().front().since==tick;
        if (n=="repeat") return a.advance(tick,{800,0,0}) && a.revisions()==2;
        return !a.find(f.serial) && a.objects().front().serial>f.serial;
    }
    auto item_back=f;
    if (n=="invalid") return !a.release(f,{nan_value});
    if (n=="model") item_back.model=9;
    if (n=="id") item_back.serial=1;
    if (n=="kind") item_back.kind=K::marker;
    if (n=="position") return !a.release(f,{0,0,0,6});
    if (n=="loaded") { item_back.kind=K::loaded; item_back.goods=1; }
    if (n=="model" || n=="id" || n=="kind") return !a.release(item_back,{});
    CHECK(a.release(item_back,{3,0,0}));
    if (n=="dropped") return a.find(f.serial)->released && a.find(f.serial)->pose.x==3.;
    if (n=="loaded") return !a.find(f.serial)->cargo() && !a.find(f.serial)->goods;
    if (n=="cannot_twice") return !a.release(f,{});
    if (n=="busy") return a.advance(tick,{9000,0,0}) && a.objects().size()==1;
    if (n=="stale") return a.advance(tick,{}) && a.take(f.serial,{3,0,0});
    const auto t=n=="limit" ? 1200u : 1210u;
    const auto d=n=="edge" ? 5000. : n=="near" ? 100. : 5000.1;
    CHECK(a.advance(t*hz,{3+d,0,0}));
    if (n=="far") return !a.find(f.serial) && a.removed()==2;
    if (n=="recycle") return count(a,K::empty)==1 && !a.objects().front().released;
    return a.find(f.serial)!=nullptr;
}

Find box() { return {5,231010,K::crate,56,0,2}; }
bool card(Name n) {
    Yard y;
    auto b=y.desk().board;
    auto v=y.specs[0];
    auto g=item;
    FreightDistances cost{1000.,2000.};
    auto f=box();
    auto p=f.point();
    const auto price=warehouse_quote(v,g,cost).value();
    if (n=="offer") return roadside_quote(v,g,cost)->lot.rate==price.lot.rate;
    if (n=="small") { g.body=Body::car; return !warehouse_quote(v,g,cost) && roadside_quote(v,g,cost); }
    if (n=="car") { v.body=Body::car; return !roadside_quote(v,g,cost); }
    if (n=="capacity") return close(price.lot.quantity,.85*std::min(v.capacity.kg/g.unit_kg,v.capacity.m3/g.unit_m3));
    if (n=="price" || n=="general" || n=="tank" || n=="dry") {
        v.attached=n=="tank" || n=="dry" ? TrailerBody::tanker : TrailerBody::general;
        g.fuel=n=="tank";
        auto q=roadside_quote(v,g,cost);
        if (n=="dry") return !q;
        CHECK(q);
        return n=="price" ? close(q->lot.rate,1.5*price.lot.rate) : q->seconds==260.;
    }
    const auto normal=b.lookup(101,Body::truck)->ticket;
    CHECK(b.advance(2));
    bool bad=true;
    if (n=="profile") b=*DepotBoard::create(goods,y.stock,42);
    else if (n=="zero") f.serial=0;
    else if (n=="serial") f.goods=100;
    else if (n=="node") f.node=1000;
    else if (n=="target") f.target=11;
    else if (n=="end") f.target=29;
    else if (n=="fuel") f.target=17;
    else if (n=="goods") f.goods=1;
    else if (n=="marker") f.kind=K::marker;
    else if (n=="empty") f.kind=K::empty;
    else if (n=="trailer") f.kind=K::loaded;
    else if (n=="future") f.since=3;
    else if (n=="radius") p[0]=20;
    else if (n=="z") p[2]=-21;
    else if (n=="invalid") p[0]=nan_value;
    else if (n=="stale_time") cost.town_m=0;
    else if (n=="no_rate") cost.load_m=12;
    else if (n=="volume") v.capacity.m3=0;
    else if (n=="wrong_body") v.body=Body::none;
    else if (n=="too_far") cost.town_m=100001;
    else bad=false;
    const auto ok=b.collect(f,p,v,cost);
    if (bad) return !ok && b.cargo().empty();
    CHECK(ok);
    const auto& c=b.cargo().front();
    const auto id=Roadside::ticket(f);
    if (n=="waiting") return !b.collect(f,p,v,cost) && b.cargo().size()==1;
    if (n=="deadline") return c.post.due==2+200*hz;
    if (n=="ticket") return c.post.ticket==id && (id>>63)==1;
    if (n=="origin") return c.post.code==9005;
    if (n=="receiver") return c.post.target==2;
    if (n=="time") return c.accepted==2 && !c.post.issued;
    if (n=="slot") return c.post.goods.id==0 && c.post.column==g.body;
    if (n=="integrity") return c.integrity==1 && c.terms.lot.kg==price.lot.kg;
    if (n=="free") return b.lookup(101,Body::truck)->ticket==normal && b.profile()==514;
    if (n=="paid") return b.finish_one(id) && b.cargo().empty();
    if (n=="stale") return !b.finish_one(normal) && b.cargo().size()==1;
    if (n=="once") return b.finish_one(id) && !b.finish_one(id);
    return false;
}

RoadField field() {
    RoadLink l;
    l.low={0,0,0}; l.high={200,0,0};
    l.front={-1,1,{}}; l.back={0,1,l.high};
    l.marks={{l.low,0},{l.high,200}};
    l.room="road"; l.width_m=14;
    return {119,"0200","",l.high,{l}};
}
bool route(Name n) {
    auto g=field();
    auto& l=g.links[0];
    auto f=box();
    DepotMap m;
    m.sites={site(200,200)};
    auto& a=m.sites[0];
    if (n=="fuel" || n=="pump") {
        f.kind=K::loaded;
        f.target=15; g.to="1500";
        if (n=="fuel") m.pumps={{14,1500,{{200,0,0},1,0,5,4,2,1500},0,true}};
    }
    if (n=="height" || n=="cabin") f.pose.z=8;
    if (n=="road") f.pose.x=23;
    if (n=="off" || n=="shoulder") f.pose.y=800;
    if (n=="yaw") f.pose.yaw=pi;
    if (n=="reverse") { std::swap(l.marks[0].xyz,l.marks[1].xyz); std::swap(l.front,l.back); }
    if (n=="far") f.pose.y=1600;
    if (n=="other") f.target=4;
    if (n=="node") f.node=1000;
    if (n=="marker") f.kind=K::marker;
    if (n=="empty") f.kind=K::empty;
    if (n=="short") f.pose.x=101;
    if (n=="wrong") a.area.centre[2]=6;
    if (n=="stop") a.action=13;
    if (n=="sold") a.has_way=false;
    if (n=="close") l.back.factor=10000;
    if (n=="isolated") l.back.remaining=-1;
    if (n=="short_gap") a.area.centre[0]+=9;
    if (n=="missing") m.sites.clear();
    if (n=="minor" || n=="edge10" || n=="exact10" || n=="outside10" ||
        n=="bad_map" || n=="mismatch" || n=="bad_goal" || n=="bad_filter") {
        auto other=g;
        l.back.factor=n=="minor" ? 15000. : n=="edge10" ? 10.001 : n=="outside10" ? 9.999 : 10.;
        if (n=="bad_map") other.dataset++;
        if (n=="mismatch") other.to="0100";
        if (n=="bad_goal") other.goal[0]=210;
        if (n=="bad_filter") other.closed="road";
        auto r=from_roadside(f,g,m,42,&other);
        if (n=="minor" || n=="edge10") return r && r->pricing->load_m==200.;
        if (n=="exact10") return r && r->pricing->load_m==2000.;
        if (n=="outside10") return r && close(r->pricing->load_m,1999.8);
        return !r;
    }
    auto r=from_roadside(f,g,m,42);
    if (n=="cabin" || n=="off") return r && !retrace(g,f.pose);
    if (n=="from") return r && r->from=="9005";
    if (n=="target") return r && r->to=="0200";
    if (n=="edition") return r && r->dataset==119 && r->edition==42;
    if (n=="cost") return r && r->pricing->town_m==200 && r->pricing->load_m==200;
    if (n=="store" || n=="fuel") return r && r->receiver->store==100*f.target;
    if (n=="short_gap") return r && r->length()==209000 && r->pricing->load_m==200;
    if (n=="road") return r && r->length()==177000;
    if (n=="height" || n=="shoulder" || n=="yaw" || n=="reverse" || n=="ok")
        return r && r->marks.back().xyz==g.goal && r->length()==200000;
    return !r;
}
bool drive(Name n) {
    Yard y;
    auto desk=y.desk();
    auto f=box();
    auto r=from_roadside(f,field(),y.map,4).value();
    r.pricing=FreightDistances{200,n=="expiry" ? 100. : 1200.};
    Order o;
    o.from=r.from; o.to=r.to;
    o.bill=Waybill{item.key,0,0,1000000000,capital,0,0,item};
    auto d=std::get<Delivery>(Delivery::create(o,r,y.specs[0],Delivery::Start::roadside));
    CHECK(d.enable_race({}, {}, {},0) && d.enable_fuel(.65));
    auto road=y.bind(y.base,d,desk);
    auto trip=y.truck(n=="remote" ? 21 : 0);
    const auto ticket=Roadside::ticket(f);
    if (n=="wrong") ++f.serial;
    if (n=="origin") ++f.node;
    if (n=="target") ++f.target;
    if (n=="trailer") f.kind=K::loaded;
    const auto bound=road.join(d,trip,nullptr,ticket,nullptr,nullptr,&f);
    if (n=="wrong" || n=="origin" || n=="target" || n=="remote" || n=="trailer")
        return !bound && !road.ticket() && road.desk()->board.cargo().empty() && !trip.state().drive.tick;
    CHECK(bound);
    if (n=="ticket") return road.ticket()==ticket && road.desk()->board.cargo().size()==1;
    if (n=="precheck") return !road.checkpoint(d) && !d.state().cargo;
    if (n=="duplicate") return !road.join(d,trip,nullptr,ticket,nullptr,nullptr,&f);
    CHECK(road.drive(d,trip,gas,load,0.));
    if (n=="accepted") return d.roadside() && !d.empty_run() && d.state().phase==Phase::driving;
    if (n=="clock") return d.state().tick==1 && road.current().now()==1 && road.desk()->board.now()==1;
    if (n=="amount") return d.state().cargo==d.order().kilograms && d.loaded().mass_kg==y.specs[0].mass_kg+static_cast<float>(d.state().cargo);
    if (n=="income") return !d.transaction_micro() && d.opening_micro()==capital;
    if (n=="no_prize") return d.race()->drivers().empty() && !d.race()->first_delivery();
    if (n=="nominal") return d.gross()==d.rate();
    if (n=="early") return !road.checkpoint(d) && !d.finished();
    if (n=="once") return road.drive(d,trip,gas,load,0.) && d.events().size()==3;
    auto abandon=n=="abandon" || n=="loss";
    for (unsigned i=1;i<5000 && !d.finished();++i)
        CHECK(road.drive(d,trip,n=="expiry" ? stop : gas,abandon ? drop : DepotAction::none,0.));
    CHECK(d.finished());
    auto g=road.checkpoint(d).value();
    auto cash=owner(g).cash;
    if (n=="abandon") return !d.success() && d.events().back().name=="forfeited";
    if (n=="loss") return cash<capital && cash==capital+d.transaction_micro();
    if (n=="expiry") return !d.success() && !d.state().received && road.desk()->board.cargo().empty() && cash<capital;
    CHECK(d.success());
    if (n=="paid") return cash>capital && d.state().received==d.order().kilograms;
    if (n=="no_win") return !owner(g).licences.count() && !d.race()->first_delivery();
    if (n=="single") return road.checkpoint(d)->save({})==g.save({}) && !road.drive(d,trip,gas,load,0.);
    if (n=="streak") return !g.consecutive_wins();
    if (n=="closed") return road.desk()->board.cargo().empty();
    if (n=="balance") return cash==capital+d.transaction_micro() && d.transaction_micro()==std::llround(d.rate()*1.e6);
    if (n=="clock_end") return g.now()==d.state().tick && g.now()==trip.state().drive.tick;
    if (n=="restored") {
        auto bytes=g.save({});
        auto after=std::get<Employment>(Employment::load({bytes.data(),bytes.size()},{},y.f));
        return after.save({})==bytes && after.condition()==g.condition();
    }
    return false;
}

bool panel(Name n) {
    using namespace presentation;
    Scene scene;
    const auto b=append_road_panel(scene);
    auto rig=append_truck(scene,.5f,true);
    TripState s; s.free_drive=true;
    auto frame=follow(scene,rig,s,s,0,16.f/9,false);
    const auto id=n=="crate" ? 26u : n=="unhook" ? 30u : n=="loaded" ? 28u : n=="empty" ? 29u : 27u;
    const auto hint=id==26 ? 20u : id==27 ? 22u : 21u;
    const auto role=(n=="free" || id>=29) ? 18u : 11u;
    show_road_panel(frame,b,{40000,3269,6,id,hint,role,11,true},16.f/9);
    const auto has=[&](std::size_t mesh) {
        const auto& cmds=frame.frame.commands;
        return std::any_of(cmds.begin(),cmds.end(),[&](const auto& c){return c.mesh==mesh && c.unlit;});
    };
    if (n=="amount") return has(b.digits+123) && has(b.digits+132) && has(b.digits+146) && has(b.digits+159);
    if (n=="price") return !has(b.base+4) && has(b.base+5);
    if (n=="free") return has(b.base+4) && !has(b.base+5);
    return has(b.title+id) && has(b.hint+hint) && has(b.role+role) && !has(b.title+13);
}

bool test(Name key) {
    const auto cut=key.find('.');
    if (cut==Name::npos) return false;
    auto group=key.substr(0,cut),n=key.substr(cut+1);
    if (group=="pads") return pads(n);
    if (group=="near") return near(n);
    if (group=="life") return life(n);
    if (group=="card") return card(n);
    if (group=="route") return route(n);
    if (group=="drive") return drive(n);
    if (group=="panel") return panel(n);
    return false;
}

// The first request type measures the clock from a supplied distance.
// A separate request takes only RNOD + destination to price the route.
template<class T> T checked(base::Result<T> v) {
    if (auto* error=std::get_if<base::Diagnostic>(&v)) throw *error;
    return std::get<T>(std::move(v));
}
int survey(const char* root) {
    using namespace assets;
    auto store=checked(adapters::open_directory(std::filesystem::u8path(root)));
    const auto c=checked(load_catalog(*store));
    const auto m=checked(oil_map(*store,c));
    std::map<unsigned,StandPoint> points_by_id;
    std::cout << std::setprecision(16);
    for (const auto& p:trip::find_sites(c)) {
        const auto& a=p.pose;
        std::cout << "S " << p.node << ' ' << static_cast<unsigned>(p.type) << ' ' << a.x << ' ' << a.y << ' ' << a.z << ' ' << p.local_targets << '\n';
        points_by_id.emplace(p.node,p);
    }
    for (unsigned i=0;i<58;++i) std::cout << "V " << i << ' ' << Roadside::visual(i) << '\n';
    std::cout << "L " << Roadside::cargo_range << ' ' << HitchLimits::range << ' ' << HitchLimits::empty_seconds
              << ' ' << Roadside::parking_seconds << ' ' << Roadside::parking_metres << '\n';
    std::map<unsigned,RoadField> graph,minor;
    char k;
    while (std::cin>>k) {
        if (k=='T') {
            double length;
            if (!(std::cin>>length)) return 3;
            std::cout << "T " << freight_seconds(length,true) << '\n';
        } else if (k=='R') {
            unsigned id,to;
            if (!(std::cin>>id>>to) || !points_by_id.count(id)) return 3;
            if (!graph.count(to)) graph.emplace(to,checked(road_field(c,depot_code(to*100),{})));
            if (!minor.count(to)) minor.emplace(to,checked(minor_road_field(c,depot_code(to*100))));
            auto route=from_roadside({id,1,K::loaded,0,0,to,points_by_id.at(id).pose},graph.at(to),m,0,&minor.at(to));
            std::cout << "R " << id << ' ' << to << ' ' << (route ? std::llround(route->pricing->load_m*1000) : -1) << '\n';
        } else return 3;
    }
    return 0;
}
} // namespace
int main(int argc,char** argv) {
    if (argc==3 && std::string_view(argv[1])=="--survey") return survey(argv[2]);
    return atomic_main(argc,argv,test);
}
