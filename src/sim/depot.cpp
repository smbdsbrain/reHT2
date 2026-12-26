#include <reht2/sim/depot.hpp>
#include <reht2/sim/steering.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::sim {
using namespace model;
namespace {
constexpr unsigned fuel_start=freight_towns+oil_terminals;
constexpr auto max_tick=std::uint64_t{0xffffffff}*hz;

unsigned address(unsigned index) noexcept {
    const auto bay=index/2;
    return bay<ordinary_bays ? bay/4*100+bay%4+1 : (freight_towns+bay-ordinary_bays)*100+1;
}
unsigned index_of(unsigned code,Body column) noexcept {
    const unsigned town=code/100,bay=code%100;
    if ((column!=Body::truck && column!=Body::car) || !bay || town>=fuel_start ||
        bay>(town<freight_towns ? 4u : 1u)) return posting_count;
    const auto base=town<freight_towns ? 4*town+bay-1 : ordinary_bays+town-freight_towns;
    return 2*base+(column==Body::car ? 1u : 0u);
}
}

std::string depot_code(unsigned value) {
    return value<10000 ? std::to_string(10000+value).substr(1) : std::string{};
}

static bool connect(Itinerary& route,const DepotMap& map,bool pickup) {
    // WAY points can lie on the driveway. Preserve graph costs and require
    // the cab to cross the real event box, even at an offset terminal.
    const DepotSite *from=nullptr,*to=nullptr;
    for (const auto& site:map.sites) {
        if (site.action!=17 || !site.has_way || site.radius || site.code>=100*freight_towns) continue;
        if (site.code%100 && depot_code(site.code)==route.from) from=&site;
        if (!(site.code%100) && depot_code(site.code)==route.to) to=&site;
    }
    bool oil=false;
    for (const auto& site:map.sites)
        if (site.action==17 && site.has_way && oil_gate(site.code) && depot_code(site.code)==route.from) {
            from=&site;
            oil=true;
            to=nullptr;
            for (const auto& pump:map.pumps)
                if (pump.action==14 && pump.has_way && fuel_target(pump.code/100) &&
                    pump.code%100==0 && depot_code(pump.code)==route.to) to=&pump;
        }
    if (pickup && !from) for (const auto& pump:map.pumps)
        if (pump.action==14 && pump.has_way && fuel_target(pump.code/100) && pump.code%100==0 &&
            depot_code(pump.code)==route.to) to=&pump;
    if ((!pickup && !from) || !to || route.marks.size()<2 || route.legs.empty() ||
        route.marks.front().mm || route.legs.back().end_mm!=route.length()) return false;
    const auto gap=[](const ReceivingArea& area,Location p)->int {
        if (inside(area,{p[0],p[1],p[2]})) return 0;
        const auto& c=area.centre;
        const auto metres=std::hypot(p[0]-c[0],p[1]-c[1],p[2]-c[2]);
        // Never join two levels or bridge a remote event to a mismatched WAY.
        if (!(metres>0 && metres<=10 && std::abs(p[2]-c[2])<=area.half_z)) return -1;
        return static_cast<int>(std::lround(1000*metres));
    };
    auto first=pickup ? 0 : gap(from->area,route.marks.front().xyz);
    const auto last=gap(to->area,route.marks.back().xyz);
    if (oil) {
        const auto& c=from->area.centre;
        const auto& p=route.marks.front().xyz;
        const auto metres=std::hypot(c[0]-p[0],c[1]-p[1],c[2]-p[2]);
        if (!(from->radius>0 && metres<=60 && std::abs(c[2]-p[2])<=2) || last!=0) return false;
        first=metres<=from->radius ? 0 : static_cast<int>(std::lround(1000*metres));
    }
    if (first<0 || last<0 || route.length()>100000000u-static_cast<unsigned>(first+last)) return false;
    const auto a=static_cast<unsigned>(first),b=static_cast<unsigned>(last);
    if (a) {
        for (auto& m:route.marks) m.mm+=a;
        for (auto& l:route.legs) l.end_mm+=a;
        route.marks.insert(route.marks.begin(),RoadMark{from->area.centre,0});
        route.legs.insert(route.legs.begin(),RoadLeg{route.legs.front().room,a,true});
    }
    if (b) {
        route.marks.push_back({to->area.centre,route.length()+b});
        route.legs.push_back({route.legs.back().room,route.length(),true});
    }
    if (route.metres) route.metres+=(a+b)*.001;
    route.receiver=to->area;
    return true;
}

bool connect_depots(Itinerary& route,const DepotMap& map) { return connect(route,map,false); }
bool connect_receiver(Itinerary& route,const DepotMap& map) { return connect(route,map,true); }

const DepotSite* depot_at(const DepotMap& map,Location p) noexcept {
    const DepotSite* selected=nullptr;
    double best=1.e12;
    for (const auto& site:map.sites) {
        const auto& c=site.area.centre;
        const double x=p[0]-c[0],y=p[1]-c[1],z=p[2]-c[2];
        const auto distance=x*x+y*y+z*z;
        if (!(distance<best)) continue;
        if (site.radius>0 ? distance>site.radius*site.radius : !inside(site.area,{p[0],p[1],p[2]})) continue;
        selected=&site;
        best=distance;
    }
    return selected;
}

std::optional<Quote> depot_quote(const DepotMap& map,const VehicleSpec& vehicle,const Posting& post) {
    if (post.goods.fuel!=oil_gate(post.code) || post.goods.fuel!=fuel_target(post.target)) return {};
    const auto d=map.leg(post.code,post.target);
    if (!d || vehicle.body!=post.column) return {};
    return warehouse_quote(vehicle,post.goods,*d);
}

std::optional<DepotBoard> DepotBoard::create(std::vector<Product> goods,Supply supply,
                                            std::uint32_t seed,unsigned progress,std::uint64_t profile) {
    if (goods.empty() || goods.size()>1024 || progress>1000000) return {};
    DepotBoard board(seed);
    board.progress_=progress;
    board.profile_=profile;
    for (unsigned i=0;i<goods.size();++i) {
        const auto& p=goods[i];
        if (p.id!=i || p.key.empty() || !p.declared.empty() ||
            (p.body!=Body::truck && p.body!=Body::car)) return {};
        if (p.fuel && !p.illegal) board.fuel_.push_back(i);
    }
    for (unsigned i=0;i<freight_towns;++i) {
        std::vector<bool> used(goods.size());
        for (auto k:supply[i]) {
            if (k>=goods.size() || used[k] || goods[k].illegal || goods[k].fuel) return {};
            used[k]=true;
            board.pools_[i*2+(goods[k].body==Body::car ? 1 : 0)].push_back(k);
        }
        board.targets_.push_back(i);
    }
    for (unsigned j=0;j<fuel_buyers;++j) board.stations_.push_back(fuel_start+j);
    board.goods_=std::move(goods);
    board.refresh(0);
    return board;
}

unsigned DepotBoard::choose(unsigned town,const std::vector<unsigned>& options,bool destinations) {
    // Removing candidates changes both the normalization and draw count.
    // Repeated products and repeated destinations have different weights.
    const auto first=town<freight_towns ? town*8 : 2*(ordinary_bays+town-freight_towns);
    const auto last=first+(town<freight_towns ? 8 : 2);
    std::vector<double> limits;
    limits.reserve(options.size());
    unsigned single=0,count=0;
    double sum=0;
    for (auto candidate:options) {
        double weight=destinations && candidate==town ? 0. : 1.;
        for (unsigned j=first;j<last;++j) if (const auto& p=rows_[j]) {
            if (destinations && p->target==candidate) weight*=.001;
            if (!destinations && p->goods.id==candidate) weight*=.25;
        }
        if (weight>0) { single=candidate; ++count; }
        sum+=weight;
        limits.push_back(sum);
    }
    if (count<=1) return single;
    const double roll=static_cast<double>(draws_.next()%1000000u)*sum*1.e-6;
    for (unsigned i=0;i<options.size();++i)
        if ((!destinations || options[i]!=town) && roll<=limits[i]) return options[i];
    return single;
}

void DepotBoard::refresh(Tick tick) {
    next_=max_tick+1;
    for (unsigned town=0;town<fuel_start;++town) {
        const bool oil=town>=freight_towns;
        const unsigned begin=index_of(town*100+1,Body::truck),end=begin+(oil ? 2 : 8);
        // Remove the entire expired cohort before weighting replacements.
        for (unsigned i=begin;i<end;++i)
            if (rows_[i] && rows_[i]->due<=tick) rows_[i].reset();
        for (unsigned i=begin;i<end;++i) {
            if (!rows_[i]) {
                const auto& choices=oil ? fuel_ : pools_[town*2+i%2];
                if (choices.empty()) continue;
                const auto id=choose(town,choices,false);
                const auto dest=choose(town,oil ? stations_ : targets_,true);
                const auto due=tick+hz*(200u+draws_.next()%300u);
                auto item=goods_[id];
                if (!oil && progress_>250000) {
                    const auto roll=draws_.next()%5;
                    if (roll==2) item=disguise(item,goods_,progress_,roll,draws_.next());
                }
                rows_[i]=Posting{address(i),dest,i%2 ? Body::car : Body::truck,
                                  std::move(item),tick,due,128*tick+i+1};
                ++revisions_;
            }
            if (rows_[i]) next_=std::min(next_,((rows_[i]->due+period-1)/period)*period);
        }
    }
}

bool DepotBoard::advance(Tick tick) {
    // Bound a single untrusted request. Longer campaigns advance incrementally.
    if (tick<now_ || tick>max_tick || tick-now_>7ull*86400*hz) return false;
    while (next_<=tick) {
        if (loaded_ && next_<*loaded_+quiet) next_=((*loaded_+quiet+period-1)/period)*period;
        else refresh(next_);
    }
    now_=tick;
    return true;
}

const Posting* DepotBoard::lookup(unsigned code,Body column) const noexcept {
    const auto i=index_of(code,column);
    return i<rows_.size() && rows_[i] ? &*rows_[i] : nullptr;
}

std::vector<Posting> DepotBoard::list(unsigned town,Body column) const {
    std::vector<Posting> result;
    if (town>=freight_towns || (column!=Body::truck && column!=Body::car)) return result;
    for (unsigned gate=1;gate<=4;++gate)
        if (const auto* p=lookup(town*100+gate,column)) result.push_back(*p);
    WorldDraws desk(static_cast<std::uint32_t>(now_/(5000ull*hz)));
    std::array<bool,9*(fuel_start+fuel_buyers)> visited{};
    for (unsigned tries=0,extra=0;tries<40 && extra<4;++tries) {
        auto other=desk.next()%(fuel_start+fuel_buyers-1);
        if (other>=town) ++other;
        const auto gate=desk.next()%9;
        auto& seen=visited[9*other+gate];
        if (seen) continue;
        seen=true;
        if (const auto* p=lookup(other*100+gate,column)) {
            result.push_back(*p);
            ++extra;
        }
    }
    return result;
}

std::optional<DepotCard> DepotBoard::preview(const DepotMap& map,const VehicleSpec& v,
                                             unsigned code,bool scanner) const {
    const auto* offer=lookup(code,v.body);
    if (!offer) return {};
    const auto quote=depot_quote(map,v,*offer);
    if (!quote) return {};
    return DepotCard{*offer,*quote,offer->goods.shown_id(scanner,static_cast<unsigned>(now_/hz))};
}

Pickup DepotBoard::take(const DepotMap& map,const VehicleSpec& v,unsigned code,Tick ticket,bool scanner) {
    if ((!cargo_.empty() && vehicle_!=v.slot) || v.trailer_type_raw || v.body==Body::none)
        return {DepotResult::wrong_vehicle,{}};
    const auto* post=lookup(code,v.body);
    if (!post) return {DepotResult::missing,{}};
    if (post->ticket!=ticket) return {DepotResult::stale,{}};
    if (post->goods.fuel && v.attached!=TrailerBody::tanker) return {DepotResult::tanker,{}};
    if (!post->goods.fuel && v.attached==TrailerBody::tanker) return {DepotResult::wrong_vehicle,{}};
    auto card=preview(map,v,code,scanner);
    if (!card) return {DepotResult::unreachable,{}};
    // The warehouse sizes the offer for an empty vehicle, then checks the
    // sum against both limits. Do not silently shrink a second shipment.
    auto weight=card->terms.lot.kg,volume=card->terms.lot.m3;
    for (const auto& entry:cargo_) {
        if (entry.post.ticket==ticket) return {DepotResult::busy,{}};
        weight+=entry.terms.lot.kg;
        volume+=entry.terms.lot.m3;
    }
    loaded_=now_;
    if (weight>v.capacity.kg || volume>v.capacity.m3) return {DepotResult::full,{}};
    // An order remains available to other drivers until the next turnover.
    vehicle_=v.slot;
    card->accepted=now_;
    cargo_.push_back(*card);
    return {DepotResult::loaded,std::move(card)};
}

bool DepotBoard::inherit(const DepotMap& map,const VehicleSpec& v,const DepotCard& card) {
    const auto& p=card.post;
    if (!profile_ || !cargo_.empty() || p.goods.id>=goods_.size() || !p.ticket ||
        p.goods.fuel!=goods_[p.goods.id].fuel || p.goods.fuel!=(v.attached==TrailerBody::tanker) ||
        p.issued>card.accepted || card.accepted>now_ || !p.left(card.accepted) ||
        !(card.integrity>=.01 && card.integrity<=1)) return false;
    auto restored=card;
    restored.post.goods=goods_[p.goods.id];
    if (restored.post.goods.key!=p.goods.key || restored.post.goods.body!=p.column) return false;
    auto q=depot_quote(map,v,restored.post);
    if (!q || q->seconds!=card.terms.seconds || q->lot.kg!=card.terms.lot.kg ||
        q->lot.m3!=card.terms.lot.m3 || q->lot.quantity!=card.terms.lot.quantity ||
        q->lot.rate!=card.terms.lot.rate || q->lot.full_value!=card.terms.lot.full_value) return false;
    restored.terms=*q;
    restored.display=p.goods.id;
    cargo_.push_back(std::move(restored));
    loaded_=now_;
    vehicle_=v.slot;
    return true;
}

bool DepotBoard::finish_one(Tick ticket) noexcept {
    if (!ticket || cargo_.size()!=1 || cargo_.front().post.ticket!=ticket) return false;
    cargo_.clear();
    loaded_=now_;
    return true;
}

unsigned DepotBoard::unload_at(const DepotMap& map,Location p) {
    const auto* site=depot_at(map,p);
    if (!cargo_.empty() && cargo_.front().post.goods.fuel) {
        const auto town=cargo_.front().post.target;
        const auto pump=std::find_if(map.pumps.begin(),map.pumps.end(),[&](const DepotSite& s) {
            return s.action==14 && s.code==town*100 && inside(s.area,{p[0],p[1],p[2]});
        });
        if (pump==map.pumps.end()) return 0;
        site=&*pump;
    } else if (!site || !site->has_way || site->action!=17 || site->code%100!=0 ||
               site->code/100>=freight_towns) return 0;
    const auto count=cargo_.size();
    cargo_.erase(std::remove_if(cargo_.begin(),cargo_.end(),[site](const DepotCard& card) {
        return card.post.target==site->code/100;
    }),cargo_.end());
    if (count!=cargo_.size()) loaded_=now_;
    return static_cast<unsigned>(count-cargo_.size());
}

Pickup DepotBoard::take_at(const DepotMap& map,Location location,const VehicleSpec& v,
                           unsigned code,Tick ticket,bool scanner) {
    const auto* site=depot_at(map,location);
    if (!site || site->action!=17 || site->code!=code || !site->has_way)
        return {DepotResult::wrong_gate,{}};
    return take(map,v,code,ticket,scanner);
}
} // namespace reht2::sim
