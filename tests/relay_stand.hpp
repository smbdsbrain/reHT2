#pragma once
#include "population_stand.hpp"
#include "train_stand.hpp"
#include "circle_stand.hpp"
#include <reht2/session/trip.hpp>
#include <reht2/session/road_fleet.hpp>
#include <reht2/session/career_tape.hpp>
#include <reht2/sim/steering.hpp>

namespace relay_stand {
using namespace population_stand;

inline void prepare(const char* root,const char* goods,const char* vehicles,const char* dest,unsigned seed) {
    auto store=adapters::open_directory(std::filesystem::u8path(root));
    auto& dir=*std::get<std::unique_ptr<ports::IReadStore>>(store);
    auto c=std::get<assets::Catalog>(assets::load_catalog(dir));
    auto gb=adapters::read_file(std::filesystem::u8path(goods),formats::goods_limit);
    auto products=std::get<std::vector<Product>>(assets::load_goods(goods,{gb.data(),gb.size()}));
    auto vb=adapters::read_file(std::filesystem::u8path(vehicles),formats::variants_limit);
    auto f=std::get<assets::Variants>(assets::load_variants(vehicles,{vb.data(),vb.size()},c));
    auto g=Employment::start(f.at(64),capital).value();
    const auto product=std::find_if(products.begin(),products.end(),[](auto& p){return p.key=="AUTO_MECCANO";});
    CHECK(product!=products.end());
    earn(g,c.vehicles.at(21),*product);
    const auto sites=assets::parking_sites(c);
    CHECK(owner(g).licences.count()==1 && g.open_competition(f,seed) &&
          g.populate(sites,f,seed) && g.launch(f,seed));
    const CompanyInputs inputs{c.dataset_id,std::get<std::uint64_t>(assets::edition_key(dir)),key(vb),key(gb)};
    const auto data=g.save(inputs);
    CHECK(valid_company_file({data.data(),data.size()}) && !Employment::load({data.data(),data.size()},inputs,f,sites).index());
    std::ofstream out(std::filesystem::u8path(dest),std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()),static_cast<std::streamsize>(data.size()));
    out.close();
    CHECK(out);
    std::cout << g.now() << ' ' << owner(g).cash << '\n';
    for (const auto& s:g.market()->stands()) if (s.hire_until) {
        const auto* rear=g.trailer(s.variant);
        if (rear) std::cout << s.site.node << ' ' << s.variant << ' ' << f.at(s.variant).slot << ' '
                            << rear->id << ' ' << rear->slot << '\n';
    }
}


constexpr DriverId account=73,second=92;
constexpr CabInput gas{{Selector::drive,1000,0}};
constexpr double eps=1.e-7;

struct Pool : World {
    train_stand::Rig kit;
    std::vector<Product> goods{item,fuel};
    Pool() {
        kit.a.slot=kit.front.slot=1;
        kit.b.slot=kit.rear.slot=2;
        specs[1]=kit.a;
        specs[2]=specs[3]=kit.b;
        specs[3].slot=3;
        specs[3].trailer_type_raw=3;
        for (auto& row:map.oil_metres) row.fill(1000.);
    }
    Train pair(bool bulk) const {
        auto parts=kit;
        if (bulk) {
            parts.b=specs[3];
            parts.rear.slot=3;
        }
        return parts.pair();
    }
    Employment staff(unsigned variant,bool more=false) const {
        auto g=Employment::start(f[0],capital).value();
        earn(g);
        if (more) earn(g);
        CHECK(g.invite(account,{f[variant],fee,money,2*money,true}) && g.hire(account)==HireStatus::hired);
        if (more) CHECK(g.invite(second,{f[28],fee,money,0,true}) && g.hire(second)==HireStatus::hired);
        CHECK(g.open_competition(f,42) && g.populate(places,f,42) && g.launch(f,42));
        CHECK(g.send(account,1,f,42));
        if (more) CHECK(g.send(second,4,f,30));
        return g;
    }
    Employment ready(unsigned variant=48,bool more=false) const {
        // The small synthetic qualifying run is shared between cases. Each
        // subsequent check owns a copy of the complete firm and its board.
        static const auto oil=staff(48),dry=staff(28),both=staff(48,true);
        return more ? both : variant==48 ? oil : dry;
    }
    Employment haul(bool bulk=true,bool dual=false,unsigned ticks=5) const {
        auto g=ready(bulk ? 48 : 28);
        auto d=desk();
        CHECK(g.wait(ticks,f,&d));
        if (dual) CHECK(g.collect(301,d));
        return g;
    }
    Employment take(bool bulk=true,bool dual=false,unsigned ticks=5) const {
        auto g=haul(bulk,dual,ticks);
        CHECK(g.exchange(account,f) && g.player_trailer() && g.control()->order);
        return g;
    }
    bool push(Employment& g,unsigned ticks=5,CabInput input=gas) const {
        std::vector<WheelRig> rigs{{},kit.front,kit.rear,kit.rear};
        rigs[3].slot=3;
        return g.drive(input,ticks,f,specs,goods,&rigs);
    }
};
inline DriverId driver(const Employment& g,DriverId id=account) {
    for (const auto& pair:g.control()->crew) if (pair.second.account==id) return pair.first;
    return 0;
}
inline const auto& pilot(const Employment& g) { return g.control()->order.value(); }
inline const auto& worker(const Employment& g) { return g.haulers().at(driver(g)); }

struct Road : Pool {
    std::shared_ptr<RoadWindow> area=std::make_shared<RoadWindow>();
    Road() {
        RoadCell room;
        room.id=1; room.name="test";
        room.levels={0}; room.level_material={1};
        area->cells={room};
    }
    Trip truck(unsigned slot,TruckPose p) const {
        Passage road;
        road.world=area;
        return Trip::create(specs.at(slot),road,{p.x,p.y,p.z,p.yaw}).value();
    }
    Delivery sale(const Employment& g,const Posting& post,bool empty=false,const Train* incoming=nullptr) const {
        const auto slot=g.garage()->owned.slot;
        auto r=path(post.code,post.target);
        r.pricing=map.leg(post.code,post.target);
        Order o;
        o.from=r.from; o.to=r.to;
        o.bill=Waybill{post.goods.label(),slot,0,1000000000,static_cast<std::uint64_t>(owner(g).cash),0,0,post.goods};
        auto d=std::get<Delivery>(Delivery::create(o,r,incoming ? incoming->combined() : specs.at(slot),
            empty ? Delivery::Start::free_cab : Delivery::Start::warehouse));
        if (incoming) CHECK(d.tow_world(*incoming));
        CHECK(d.enable_race({},{},{},g.consecutive_wins()));
        CHECK(g.condition() ? d.resume_fuel(*g.condition()) : d.enable_fuel(.65));
        return d;
    }
    RoadFleet bind(const Employment& g,Delivery& d,const DepotBoard& b) const {
        auto jobs=desk();
        jobs.board=b;
        return RoadFleet::begin(g,d,f,specs,goods,&jobs).value();
    }
};

} // namespace relay_stand
