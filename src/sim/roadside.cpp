#include <reht2/sim/roadside.hpp>
#include <reht2/sim/hitch.hpp>
#include <reht2/sim/depot.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace reht2::sim {
namespace {
using namespace model;
using Kind=FindKind;

bool valid(Location p) {
    return std::all_of(p.begin(),p.end(),[](double x){ return std::abs(x)<1.e6; });
}
double distance(const TruckPose& p,Location v) {
    return std::hypot(p.x-v[0],p.y-v[1],p.z-v[2]);
}
} // namespace

bool Roadside::fits(PadKind site,Kind k) noexcept {
    switch (site) {
    case PadKind::hidden: return k==Kind::marker || k==Kind::crate;
    case PadKind::road: return k==Kind::loaded;
    case PadKind::base: return k==Kind::empty;
    case PadKind::parking: return k==Kind::parked;
    }
    return false;
}
const char* Roadside::visual(unsigned spot) noexcept {
    constexpr const char* names[]={"PFiat","PVolga","PAvensis","PBmwM5","PGazelle","PSobol","PPatrol",
        "POffroad","PPickup","PMarera","PMegan","PMini","POka","PVan"};
    if (spot<56) return names[spot/4];
    return spot==56 ? "AnmObj0231" : spot==57 ? "AnmObj0241" : "";
}
const char* Roadside::name(Kind k) noexcept {
    constexpr const char* names[]={"marker","crate","empty","loaded","parked"};
    return unsigned(k)<5 ? names[unsigned(k)] : "unknown";
}

std::optional<Roadside> Roadside::create(std::vector<StandPoint> sites,const std::vector<Variant>& fleet,
        const std::vector<Product>& goods,unsigned seed,Tick now) {
    if (sites.size()>1000 || now>std::numeric_limits<Tick>::max()-period) return {};
    Roadside yard(seed);
    std::set<unsigned> ids;
    for (const auto& s:sites) {
        const auto& p=s.pose;
        if (s.node>=1000 || !ids.insert(s.node).second || s.type>PadKind::parking ||
            s.room.empty() || !valid({p.x,p.y,p.z}) || !(std::abs(p.yaw)<=4.)) return {};
    }
    for (const auto& v:fleet) if (v.kind==VehicleKind::semitrailer) {
        if (v.id>=fleet.size() || &fleet[v.id]!=&v) return {};
        (v.tanker ? yard.tank_ : yard.box_).push_back(v.id);
    }
    for (const auto& p:goods) if (!p.illegal && p.body!=Body::none) {
        if (p.id>=goods.size() || &goods[p.id]!=&p) return {};
        if (p.fuel) yard.fuel_=p.id;
        else yard.goods_.push_back(p.id);
    }
    yard.now_=now;
    yard.next_=now+period;
    yard.sites_=std::move(sites);
    yard.fill(nullptr);
    return yard;
}

void Roadside::fill(const Location* driver) {
    const auto pick=[&](std::size_t n)->unsigned {
        return n<2 ? 0u : draws_.next()%static_cast<unsigned>(n);
    };
    constexpr unsigned family[]={275,276,274,261,262,263,264,265,266,267,268,269,270,271};
    std::array<unsigned,5> present{};
    std::array<unsigned,56> uses{};
    std::array<bool,1000> busy{};
    for (const auto& f:objects_) {
        if (!f.released) {
            busy[f.node]=true;
            ++present[unsigned(f.kind)];
        }
        if (f.kind==Kind::parked) ++uses[f.model];
    }
    const auto place=[&](Kind kind,unsigned want) {
        if (present[unsigned(kind)]>=want) return;
        std::vector<const StandPoint*> pool;
        for (const auto& site:sites_) {
            if (busy[site.node] || !fits(site.type,kind) || (driver && distance(site.pose,*driver)<avoid)) continue;
            const auto& p=site.pose;
            if (driver && std::any_of(objects_.begin(),objects_.end(),[&](const auto& f){
                return f.released && distance(f.pose,{p.x,p.y,p.z})<14.;
            })) continue;
            pool.push_back(&site);
        }
        for (auto i=present[unsigned(kind)];i<want && !pool.empty() && objects_.size()<512;++i) {
            const auto j=pick(pool.size());
            const auto& spot=*pool[j];
            pool.erase(pool.begin()+j);
            Find f{spot.node,0,kind,0,0,0,spot.pose,now_};
            if (kind==Kind::marker) { f.serial=next_hidden_++; f.model=57; }
            if (kind==Kind::crate) { f.serial=next_crate_++; f.model=56; }
            bool liquid=false;
            if (f.trailer()) {
                const bool fuel_ok=!tank_.empty() && (kind==Kind::empty || fuel_);
                const bool dry_ok=!box_.empty() && (kind==Kind::empty || !goods_.empty());
                if (!fuel_ok && !dry_ok) return;
                liquid=fuel_ok && (!dry_ok || pick(3)==0);
                const auto& models=liquid ? tank_ : box_;
                f.serial=next_trailer_++;
                f.model=models[pick(models.size())];
            }
            if (f.cargo()) {
                if (!liquid && goods_.empty()) return;
                f.goods=liquid ? *fuel_ : goods_[pick(goods_.size())];
                const auto first=liquid ? first_buyer : 0u;
                const auto total=liquid ? fuel_buyers : freight_towns;
                const auto start=pick(total);
                unsigned offset=0;
                for (;offset<total;++offset) {
                    f.target=first+(start+offset)%total;
                    if (!(spot.local_targets & (1u<<f.target))) break;
                }
                if (offset==total) continue;
            }
            if (kind==Kind::parked) {
                std::array<double,56> weight{};
                double total=0;
                for (unsigned n=0;n<56;++n) { weight[n]=std::pow(.75,uses[n]); total+=weight[n]; }
                auto rank=pick(1000000)*1.e-6*total;
                while (f.model<55 && rank>=weight[f.model]) rank-=weight[f.model++];
                ++uses[f.model];
                const auto group=f.model/4;
                // The first generation follows the original family numbering.
                // Keep later generations separate even in very long campaigns.
                const auto seq=cars_[group]++;
                f.serial=seq<1000 ? family[group]*1000+seq : 1000000+seq*14+group;
            }
            busy[f.node]=true;
            objects_.push_back(f);
            ++revisions_;
        }
    };
    place(Kind::marker,10);
    place(Kind::empty,28);
    place(Kind::loaded,10);
    place(Kind::crate,10);
    place(Kind::parked,40);
}

const Find* Roadside::find(unsigned serial) const noexcept {
    for (const auto& f:objects_) if (f.serial==serial) return &f;
    return nullptr;
}

const Find* Roadside::near(Location p,bool trailer,double range) const noexcept {
    const Find* best=nullptr;
    if (!valid(p) || !(range>0 && range<=1e5)) return best;
    for (const auto& f:objects_) {
        if (trailer ? !f.trailer() : f.kind!=Kind::crate) continue;
        const auto d=distance(f.pose,p);
        if (d<range || (best && d==range && f.serial<best->serial)) { best=&f; range=d; }
    }
    return best;
}

bool Roadside::take(unsigned serial,Location p) {
    const auto* f=find(serial);
    if (!f || f!=near(p,f->trailer(),f->trailer() ? HitchLimits::range : cargo_range)) return false;
    objects_.erase(objects_.begin()+(f-objects_.data()));
    ++removed_;
    return true;
}

bool Roadside::release(Find f,TruckPose pose) {
    if (objects_.size()>=512 || find(f.serial) || f.serial<101000 || !f.trailer() ||
        !valid({pose.x,pose.y,pose.z}) || !(std::abs(pose.yaw)<=4.) ||
        (std::find(box_.begin(),box_.end(),f.model)==box_.end() &&
         std::find(tank_.begin(),tank_.end(),f.model)==tank_.end())) return false;
    f.released=true;
    f.kind=Kind::empty;
    f.goods=f.target=0;
    f.since=now_;
    f.pose=pose;
    objects_.push_back(f);
    ++revisions_;
    return true;
}

bool Roadside::advance(Tick now,Location driver) {
    if (now<now_ || now>std::numeric_limits<Tick>::max()-period || !valid(driver)) return false;
    now_=now;
    if (now<next_) return true;
    next_=now+period-(now-next_)%period;
    const auto end=std::remove_if(objects_.begin(),objects_.end(),[&](const auto& f) {
        if (f.kind==Kind::parked) return now-f.since>parking_seconds*hz && distance(f.pose,driver)>parking_metres;
        return f.released && remove_abandoned(now-f.since,distance(f.pose,driver),f.cargo());
    });
    removed_+=static_cast<unsigned>(objects_.end()-end);
    objects_.erase(end,objects_.end());
    fill(&driver);
    return true;
}

std::optional<Quote> roadside_quote(VehicleSpec vehicle,const Product& goods,FreightDistances cost) {
    // At a pickup the physical volume and payload are known only after
    // choosing a vehicle. Small packaged goods can also go in a lorry.
    if (vehicle.body==Body::truck && goods.body==Body::car && !goods.fuel) vehicle.body=Body::car;
    return warehouse_quote(vehicle,goods,cost);
}

bool DepotBoard::collect(const Find& f,Location p,const VehicleSpec& v,FreightDistances cost) {
    if (!profile_ || !cargo_.empty() || !f.cargo() || f.goods>=goods_.size() || f.node>=1000 ||
        !f.serial || f.released || f.since>now_ || (f.target>=freight_towns && !fuel_target(f.target)) ||
        (f.trailer() && v.attached==TrailerBody::none) || !valid(p) ||
        !(distance(f.pose,p)<(f.trailer() ? HitchLimits::range : Roadside::cargo_range))) return false;
    const auto& g=goods_[f.goods];
    if (g.id!=f.goods || g.fuel!=fuel_target(f.target) || g.illegal) return false;
    const auto terms=roadside_quote(v,g,cost);
    if (!terms || !(terms->seconds>0 && terms->seconds<=max_seconds)) return false;
    const auto span=static_cast<Tick>(terms->seconds*hz);
    if (now_>std::numeric_limits<Tick>::max()-span) return false;
    Posting post{9000+f.node,f.target,g.body,g,f.since,now_+span,Roadside::ticket(f)};
    cargo_.push_back({post,*terms,g.id,now_,1.});
    loaded_=now_;
    vehicle_=v.slot;
    return true;
}

std::optional<Itinerary> from_roadside(const Find& f,const RoadField& field,const DepotMap& map,std::uint64_t edition,const RoadField* minor) {
    if (!f.cargo() || f.node>=1000 || (f.target>=freight_towns && !fuel_target(f.target)) ||
        field.to!=depot_code(f.target*100)) return {};
    auto result=roadside_path(field,f.point(),minor);
    if (!result || result->guide.cost_mm<100000 || result->guide.cost_mm>100000000) return {};
    auto& leg=result->road;
    leg.from=depot_code(9000+f.node);
    leg.edition=edition;
    const auto m=static_cast<double>(result->guide.cost_mm)*.001;
    leg.pricing=FreightDistances{m,m};
    if (!connect_receiver(leg,map) || leg.length()<100000) return {};
    return std::move(leg);
}
} // namespace reht2::sim
