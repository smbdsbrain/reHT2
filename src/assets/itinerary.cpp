#include <reht2/assets/itinerary.hpp>
#include <reht2/assets/oil.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/assets/parking.hpp>
#include <reht2/assets/roadworks.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>

namespace reht2::assets {
namespace {
using namespace model;
using Point = formats::Point;

struct Arc {
    std::size_t next;
    double length;
    const formats::Segment* segment;
    const std::string* room;
    bool reverse;
    std::uint32_t link;
};
struct Vertex {
    Point point;
    std::vector<Arc> edges;
    double best = std::numeric_limits<double>::infinity();
    const Arc* parent = nullptr;
    std::size_t previous = 0;
};

double millimetres(const Point& a, const Point& b) {
    double sum = 0;
    for (unsigned i=0;i<3;++i) {
        const double delta = a[i] - b[i];
        sum += delta*delta;
    }
    if (!(sum <= 1e12)) throw base::Diagnostic{"ENV",0,"VDAT","coordinate_range"};
    return std::sqrt(sum)*1000;
}

// Fejer's first rule on [0,1]. Integrate the speed of a cubic interpolated
// at nine Chebyshev roots. Mirrored nodes have equal weights. No dependence
// on the number of drawing/position marks.
double cubic_mm(const formats::Segment& s) {
    if (s.points.size()!=4)
        throw base::Diagnostic{"ENV",s.offset,"VDAT","unsupported_curve"};
    const auto& p = s.points;
    const auto speed = [&](double t) {
        const double u = 1-t;
        double squared = 0;
        for (unsigned i=0;i<3;++i) {
            const double tangent = u*u*(p[1][i]-p[0][i]) + 2*t*u*(p[2][i]-p[1][i])
                                 + t*t*(p[3][i]-p[2][i]);
            squared += tangent*tangent;
        }
        return 3000*std::sqrt(squared);
    };
    constexpr double nodes[]{.00759612349389599, .06698729810778065,
                             .17860619515673032, .32898992833716556};
    constexpr double weights[]{.026368324954953375, .08959435626102291,
                               .1320186112705022, .16542258758406822};
    double total = .17319223985890653*speed(.5);
    for (unsigned k=0;k<4;++k) total += weights[k]*(speed(nodes[k])+speed(1-nodes[k]));
    return total;
}

// Bit zero of RSEG/ATTR selects a curve. An unflagged array is a
// polyline even if its number of vertices happens to be 3n+1.
double length_mm(const formats::Segment& s, bool waybill) {
    double length = 0;
    for (std::size_t j=1;j<s.points.size();++j) {
        const double gap = millimetres(s.points[j-1],s.points[j]);
        length += waybill ? gap : std::floor(gap+.5);
    }
    if (waybill && (s.flags&1)) length = cubic_mm(s);
    if (!(length >= .5 && length <= 100000000))
        throw base::Diagnostic{"ENV",s.offset,"RSEG","segment_length"};
    return length;
}

template<class Emit> void trace(const Arc& arc, bool waybill, Emit append) {
    const auto& pts = arc.segment->points;
    const auto at = [&](std::size_t j) -> const Point& {
        return pts[arc.reverse ? pts.size()-1-j : j];
    };
    if (!waybill || !(arc.segment->flags&1)) {
        double offset = 0;
        for (std::size_t j=1;j<pts.size();++j) {
            const double gap = millimetres(at(j-1),at(j));
            offset += waybill ? gap : std::floor(gap+.5);
            append(at(j), offset);
        }
        return;
    }
    // Chords only apportion the already measured arc between interior marks.
    constexpr unsigned count = 128;
    std::array<Point,count+1> xyz{};
    std::array<double,count+1> chord{};
    xyz[0]=at(0);
    for (unsigned k=1;k<=count;++k) {
        const double t = static_cast<double>(k)/count, u = 1-t;
        for (unsigned i=0;i<3;++i)
            xyz[k][i] = u*u*u*at(0)[i]+3*t*u*u*at(1)[i]+3*t*t*u*at(2)[i]+t*t*t*at(3)[i];
        chord[k]=chord[k-1]+millimetres(xyz[k-1],xyz[k]);
    }
    for (unsigned k=1;k<count;++k) append(xyz[k],arc.length*(chord[k]/chord.back()));
    append(xyz.back(),arc.length);
}

class Graph {
    std::map<Point,std::size_t> index_;
    std::vector<Vertex> nodes_;
    std::map<std::string,Point> docks_;
    bool closed_found_ = false;
    bool minor_roads_=false;
    std::uint32_t links_=0;

    std::size_t node(const Point& p) {
        const auto id = nodes_.size();
        const auto found = index_.emplace(p,id);
        if (found.second) nodes_.push_back({p,{}});
        return found.first->second;
    }

    void join(std::size_t a, std::size_t b, double mm,
              const std::string& room, const formats::Segment* segment) {
        const auto id=segment ? links_++ : ~std::uint32_t{0};
        nodes_[a].edges.push_back({b,mm,segment,&room,false,id});
        nodes_[b].edges.push_back({a,mm,segment,&room,true,id});
    }

    // Only pair unique seams within 0.05 mm. At least
    // one end must be dangling. A real road or a cluster is never a seam.
    void link_seams() {
        constexpr double tolerance=.00005;
        const auto none=nodes_.size();
        std::vector<std::size_t> near(none,none);
        // Bound work for a malformed map with a dense column of endpoints.
        std::size_t comparisons=0;
        for (auto it=index_.begin();it!=index_.end();++it) {
            const auto& p=it->first;
            const auto a=it->second;
            auto next=it;
            while (++next!=index_.end() && next->first[0]-p[0]<=tolerance) {
                if (++comparisons>128*none)
                    throw base::Diagnostic{"ENV",0,"route","dense_endpoints"};
                const auto& q=next->first;
                if (std::abs(p[1]-q[1])>tolerance || std::abs(p[2]-q[2])>tolerance ||
                    millimetres(p,q)>1000*tolerance) continue;
                const auto b=next->second;
                near[a]=near[a]==none ? b : none+1;
                near[b]=near[b]==none ? a : none+1;
            }
        }
        for (std::size_t a=0;a<none;++a) {
            const auto b=near[a];
            if (b>=none || near[b]!=a || nodes_[a].edges.size()!=1 ||
                nodes_[b].edges.size()>2 || nodes_[a].edges.front().next==b) continue;
            join(a,b,0,*nodes_[a].edges.front().room,nullptr);
            near[b]=none;
        }
    }

    void read(const Catalog& catalog, const std::string& closed, bool waybill, bool freight) {
        for (const auto& map : catalog.maps) for (const auto& room : map.way.rooms) {
            for (const auto& n : room.nodes) {
                std::string name;
                if (n.name.size()==15 && !n.name.compare(0,11,"node_store_")) name=n.name.substr(11);
                else if (freight && n.name=="gasholder_BB") name="1201";
                else if (freight && !n.name.compare(0,14,"node_car_fuel_")) {
                    for (unsigned i=0;i<fuel_stops.size();++i) if (fuel_stops[i].road==n.name)
                        name=std::to_string((first_buyer+i)*100);
                }
                if (name.empty()) continue;
                if (!docks_.emplace(name,n.position).second)
                    throw base::Diagnostic{map.path,0,"RNOD","ambiguous_depot"};
            }
            if (room.name == closed) { closed_found_ = true; continue; }
            for (const auto& s : room.segments) {
                if (s.points.size()<2) throw base::Diagnostic{map.path,s.offset,"RSEG","short_segment"};
                const auto length = length_mm(s,waybill);
                const auto a = node(s.points.front());
                const auto b = node(s.points.back());
                join(a,b,length,room.name,&s);
            }
        }
        if (freight && closed.empty()) link_seams();
        // Only the two measured longitudinal breaks in BG05. Never snap
        // arbitrary nearby lanes, bridges, or endpoints of a closed room.
        for (const auto& pair : {std::pair<double,double>{1627.2,1627.25},{1622.8,1622.75}}) {
            const auto a = index_.find({pair.first,3330,15});
            const auto b = index_.find({pair.second,3330,15});
            if (a == index_.end() || b == index_.end()) continue;
            const auto& left = nodes_[a->second].edges;
            const auto& right = nodes_[b->second].edges;
            if (left.size()!=1 || right.size()!=1) continue;
            const auto& end = left.front();
            const auto& start = right.front();
            if (*end.room!="room_bg05" || *start.room!=*end.room || !end.reverse || start.reverse ||
                end.segment->flags!=start.segment->flags || (end.segment->flags!=5 && end.segment->flags!=9)) continue;
            join(a->second,b->second,50,*end.room,nullptr);
        }
    }

    std::size_t dock(const std::string& name) const {
        const auto d = docks_.find(name);
        if (d==docks_.end()) throw base::Diagnostic{"ENV",0,"RNOD","unknown_depot"};
        const auto v = index_.find(d->second);
        if (v==index_.end()) throw base::Diagnostic{"ENV",0,"route","unreachable"};
        return v->second;
    }

    // Direction is relative to VDAT order. The third ATTR field selects
    // a road cost class. Keep this cost out of the physical odometer.
    double cost(const Arc& edge,bool reversed=false) const {
        if (!edge.segment) return 0;
        const auto& s=*edge.segment;
        const double factor=s.lanes==2 ? 1.5 : s.lanes==3 ? 2. : 1.;
        const bool restricted=(s.flags & (64u | (edge.reverse!=reversed ? 4u : 8u)))!=0;
        return edge.length*factor*(restricted && !minor_roads_ ? 10000. : 1.);
    }

    // With no destination, traverse the transpose until every cost to
    // the starting vertex is known. The predecessor then points home.
    void distances(std::size_t a,std::optional<std::size_t> b,bool priced,bool strict=false,
                   std::optional<std::uint32_t> blocked={},bool transpose=true) {
        for (auto& vertex:nodes_) {
            vertex.best=std::numeric_limits<double>::infinity();
            vertex.parent=nullptr;
        }
        std::set<std::pair<double,std::size_t>> queue;
        nodes_[a].best = 0;
        queue.emplace(0,a);
        while (!queue.empty()) {
            const auto [distance,id] = *queue.begin();
            queue.erase(queue.begin());
            if (b && id==*b) break;
            for (const auto& edge : nodes_[id].edges) {
                auto& n = nodes_[edge.next];
                if (blocked && edge.segment && *blocked==edge.link) continue;
                const auto travel=priced ? cost(edge,!b && transpose) : edge.length;
                // Through traffic may never take a forbidden shortcut, even
                // if the legal detour is more than 10000 times longer.
                if (strict && edge.segment && travel>=10000.*edge.length) continue;
                const auto next_cost=distance+travel;
                if (next_cost>=n.best) continue;
                queue.erase({n.best,edge.next});
                n.best = next_cost;
                n.previous = id;
                n.parent = &edge;
                queue.emplace(n.best,edge.next);
            }
        }
    }

    double search(std::size_t a, std::size_t b, bool priced) {
        distances(a,b,priced);
        if (!nodes_[b].parent) throw base::Diagnostic{"ENV",0,"route","unreachable"};
        if (nodes_[b].best>100000000) throw base::Diagnostic{"ENV",0,"route","too_long"};
        return nodes_[b].best/1000.;
    }

    void directions(TrafficGoal& goal,std::optional<std::uint32_t> blocked={}) {
        distances(goal.vertex,std::nullopt,true,true,blocked);
        goal.next.assign(nodes_.size(),TrafficGoal::Next{});
        for (std::size_t i=0;i<nodes_.size();++i) {
            const auto* v=&nodes_[i];
            if (!std::isfinite(v->best)) continue;
            auto& next=goal.next[i];
            next.cost=v->best*.001;
            while (v->parent && !v->parent->segment) v=&nodes_[v->previous];
            if (v->parent) {
                next.link=v->parent->link;
                next.forward=v->parent->reverse;
            }
        }
    }

    // Compute alternate goal tables with the same seams, costs and link
    // indices. A temporary closure must never reopen a forbidden shortcut.
    void detours(const Catalog& catalog,TrafficNetwork& map) {
        WorkReader reader;
        reader.read(catalog);
        std::size_t entries=0;
        for (const auto& site:reader.events.sites) if (site.fall) {
            for (std::uint32_t i=0;i<map.links.size();++i) {
                const auto& road=map.links[i];
                if ((!road.legal(true) && !road.legal(false)) || road.marks.empty() ||
                    !site.fall->matches(road.marks.front().xyz,road.marks.back().xyz)) continue;
                entries+=nodes_.size()*(map.goals.size()+(map.parking ? map.parking->stores.size() : 0));
                if (entries>2000000) throw base::Diagnostic{"ENV",i,"traffic","detour_limit"};
                TrafficDetour d{i,map.goals,{}};
                if (map.parking) d.stores=map.parking->stores;
                for (auto& goal:d.goals) directions(goal,i);
                for (auto& goal:d.stores) directions(goal,i);
                map.detours.push_back(std::move(d));
            }
        }
    }

public:
    std::vector<TrafficLink> geometry() const {
        if (links_>100000 || nodes_.size()>200000)
            throw base::Diagnostic{"ENV",0,"traffic","network_limit"};
        std::vector<TrafficLink> links(links_);
        std::size_t samples=0;
        for (std::size_t v=0;v<nodes_.size();++v) for (const auto& arc:nodes_[v].edges) {
            if (!arc.segment || arc.reverse) continue;
            const auto& segment=*arc.segment;
            auto& link=links[arc.link];
            link.a=static_cast<std::uint32_t>(v);
            link.b=static_cast<std::uint32_t>(arc.next);
            link.flags=segment.flags;
            link.road_class=segment.lanes;
            link.junction_a=nodes_[v].edges.size()>2;
            link.junction_b=nodes_[arc.next].edges.size()>2;
            link.width=segment.width[0];
            link.room=*arc.room;
            link.marks.push_back({nodes_[v].point,0.});
            trace(arc,true,[&](const Point& p,double offset) {
                if (++samples>1000000) throw base::Diagnostic{"ENV",0,"traffic","sample_limit"};
                if (offset>link.marks.back().metres*1000.) link.marks.push_back({p,offset*.001});
            });
        }
        return links;
    }

    RoadSurvey survey(const Catalog& catalog) {
        read(catalog,{},true,true);
        RoadSurvey out{catalog.dataset_id,geometry(),{},{}};
        for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms)
            for (const auto& n:room.nodes) {
                if (n.flag&8u) continue;
                const auto it=index_.find(n.position);
                if (it!=index_.end()) out.anchors.push_back(static_cast<std::uint32_t>(it->second));
            }
        for (std::size_t v=0;v<nodes_.size();++v) for (const auto& arc:nodes_[v].edges)
            if (!arc.segment && !arc.reverse)
                out.seams.emplace_back(static_cast<std::uint32_t>(v),static_cast<std::uint32_t>(arc.next));
        return out;
    }

    TrafficNetwork traffic(const Catalog& catalog,const std::string& closed,bool parking,bool slides) {
        read(catalog,closed,true,true);
        if (!closed.empty() && !closed_found_) throw base::Diagnostic{"ENV",0,"room","unknown_closure"};
        TrafficNetwork out{catalog.dataset_id,closed,geometry(),{}};
        if (parking) {
            out.parking.emplace();
            for (const auto& site:parking_sites(catalog)) {
                if (site.kind!=SiteKind::market || !site.enabled) continue;
                const auto at=index_.find(site.position);
                if (at!=index_.end())
                    out.parking->stands.push_back({site.node,static_cast<std::uint32_t>(at->second)});
            }
        }
        std::uint32_t ordinal=0;
        for (const auto& map:catalog.maps) for (const auto& room:map.way.rooms)
            for (const auto& n:room.nodes) {
                const auto id=ordinal++;
                const bool store=parking && n.name.size()==15 && !n.name.compare(0,11,"node_store_") &&
                    n.name.find_first_not_of("0123456789",11)==std::string::npos;
                if ((!store && n.flag!=2) || room.name==closed) continue;
                const auto at=index_.find(n.position);
                if (at==index_.end()) {
                    if (!closed.empty()) continue;
                    throw base::Diagnostic{map.path,0,"traffic","unconnected_target"};
                }
                auto& goals=store ? out.parking->stores : out.goals;
                const auto total=out.goals.size()+(parking ? out.parking->stores.size() : 0);
                if (goals.size()>=64 || (total+1)*nodes_.size()>2000000)
                    throw base::Diagnostic{"ENV",0,"traffic","target_limit"};
                TrafficGoal goal{id,static_cast<std::uint32_t>(at->second),n.position,{}};
                directions(goal);
                if (store) for (std::size_t k=11;k<15;++k)
                    goal.store=goal.store*10+static_cast<unsigned>(n.name[k]-'0');
                goals.push_back(std::move(goal));
            }
        if (out.goals.empty()) throw base::Diagnostic{"ENV",0,"traffic","no_targets"};
        if (slides) detours(catalog,out);
        return out;
    }

    RoadField field(const Catalog& catalog,const std::string& to,const std::string& closed,bool minor=false) {
        minor_roads_=minor;
        read(catalog,closed,true,true);
        if (!closed.empty() && !closed_found_) throw base::Diagnostic{"ENV",0,"room","unknown_closure"};
        const auto goal=dock(to);
        distances(goal,std::nullopt,true);
        RoadField out{catalog.dataset_id,to,closed,nodes_[goal].point,{}};
        // Stable indices in the same traversal order as the links below.
        // Pointers are only temporary keys while the catalog is alive.
        std::map<const formats::Segment*,std::size_t> ids;
        for (const auto& origin:nodes_) for (const auto& edge:origin.edges)
            if (edge.segment && !edge.reverse) ids.emplace(edge.segment,ids.size());
        out.links.reserve(ids.size());
        const auto exit=[&](const Vertex& node,double factor) {
            const auto remaining=std::isfinite(node.best) ? node.best/1000. : -1.;
            RoadLink::Exit result{remaining,factor,node.parent ? nodes_[node.previous].point : node.point};
            // The search was reversed: a reversed parent arc now means
            // forward traversal. Zero-cost room seams are not drivable links.
            const auto* v=&node;
            while (v->parent && !v->parent->segment) v=&nodes_[v->previous];
            if (v->parent) result.then=RoadLink::Hop{ids.at(v->parent->segment),v->parent->reverse};
            return result;
        };
        std::size_t count=0;
        for (const auto& origin:nodes_) for (const auto& edge:origin.edges) {
            if (!edge.segment || edge.reverse) continue;
            RoadLink link;
            link.room=*edge.room;
            link.width_m=edge.segment->width[0];
            link.low=link.high=origin.point;
            link.front=exit(origin,cost(edge,true)/edge.length);
            link.back=exit(nodes_[edge.next],cost(edge)/edge.length);
            link.marks.push_back({origin.point,0});
            trace(edge,true,[&](const Point& p,double offset) {
                if (++count>1000000) throw base::Diagnostic{"ENV",0,"route","too_many_samples"};
                for (unsigned j=0;j<3;++j) {
                    link.low[j]=std::min(link.low[j],p[j]);
                    link.high[j]=std::max(link.high[j],p[j]);
                }
                link.marks.push_back({p,offset*.001});
            });
            out.links.push_back(std::move(link));
        }
        // Index only the tiles that can overlap the query sphere. Bound
        // index size independently of map extent and fall back to a scan.
        constexpr std::size_t limit=262144;
        for (std::size_t i=0;i<out.links.size();++i) {
            const auto& road=out.links[i];
            const auto left=out.tile(road.low[0]-out.radius),right=out.tile(road.high[0]+out.radius);
            const auto bottom=out.tile(road.low[1]-out.radius),top=out.tile(road.high[1]+out.radius);
            const auto area=static_cast<std::uint64_t>(1+right-left)*static_cast<unsigned>(1+top-bottom);
            if (area>limit-out.cells.size()) {
                out.cells={};
                return out;
            }
            for (auto x=left;x<=right;++x) for (auto y=bottom;y<=top;++y)
                out.cells.push_back({x,y,i});
        }
        std::sort(out.cells.begin(),out.cells.end());
        return out;
    }

    model::DepotMap::Costs tariffs(const Catalog& catalog,const std::string& closed) {
        read(catalog,closed,true,true);
        if (!closed.empty() && !closed_found_) throw base::Diagnostic{"ENV",0,"room","unknown_closure"};
        model::DepotMap::Costs rows{};
        const auto code=[](unsigned town,unsigned gate) { return std::to_string(10000+town*100+gate).substr(1); };
        // One transpose search answers all loading gates for that destination.
        for (unsigned to=0;to<rows.size();++to) {
            distances(dock(code(to,0)),std::nullopt,true);
            for (unsigned from=0;from<rows.size();++from) if (from!=to)
                for (unsigned gate=0;gate<rows[from].size();++gate) {
                    const auto best=nodes_[dock(code(from,gate))].best;
                    if (best>=100000. && best<=100000000.) rows[from][gate][to]=best/1000.;
                }
        }
        return rows;
    }

    DepotMap::OilCosts fuel_tariffs(const Catalog& catalog,const std::string& closed) {
        read(catalog,closed,true,true);
        if (!closed.empty() && !closed_found_) throw base::Diagnostic{"ENV",0,"room","unknown_closure"};
        DepotMap::OilCosts costs{};
        for (unsigned i=0;i<costs.size();++i) {
            const auto source=dock(std::to_string((freight_towns+i)*100+1));
            // One forward search per terminal, without transposing the graph.
            distances(source,std::nullopt,true,false,{},false);
            for (unsigned j=0;j<costs[i].size();++j) {
                const auto best=nodes_[dock(std::to_string((first_buyer+j)*100))].best;
                if (best>=100000. && best<=100000000.) costs[i][j]=best/1000.;
            }
        }
        return costs;
    }

    Itinerary build(const Catalog& catalog, const Order& order, std::uint64_t edition) {
        const bool freight=order.bill && order.bill->product;
        read(catalog,order.closed,order.bill.has_value(),freight);
        if (!order.closed.empty() && !closed_found_) throw base::Diagnostic{"ENV",0,"room","unknown_closure"};
        const auto a = dock(order.from), b = dock(order.to);
        if (a==b) throw base::Diagnostic{"ENV",0,"route","same_depot"};
        Itinerary out{order.from,order.to,order.closed,catalog.dataset_id,edition,{},{}};
        if (freight) {
            if (order.from.size()!=4 || order.to.size()!=4 ||
                order.from.find_first_not_of("0123456789")!=order.from.npos ||
                order.to.find_first_not_of("0123456789")!=order.to.npos ||
                order.to.substr(2)!="00" || order.from.substr(0,2)==order.to.substr(0,2))
                throw base::Diagnostic{"ENV",0,"route","invalid_town_pair"};
            if (order.bill->product->fuel) {
                const auto value=[](const std::string& s) {
                    unsigned n=0;
                    for (char ch:s) n=n*10+static_cast<unsigned>(ch-'0');
                    return n;
                };
                if (!oil_gate(value(order.from)) || !fuel_target(value(order.to)/100))
                    throw base::Diagnostic{"ENV",0,"route","invalid_fuel_route"};
                const auto length=search(a,b,true);
                out.pricing=FreightDistances{length,length};
            } else {
                const auto town=dock(order.from.substr(0,2)+"00");
                // The last search selects the path for the driver's departure.
                const auto allowance=search(town,b,true);
                out.pricing=FreightDistances{search(a,b,true),allowance};
            }
        } else search(a,b,false);
        std::vector<const Arc*> path;
        for (auto v=b; v!=a; v=nodes_[v].previous) path.push_back(nodes_[v].parent);
        out.marks.push_back({nodes_[a].point,0});
        double accumulated = 0;
        std::size_t samples = 0;
        for (auto it=path.rbegin();it!=path.rend();++it) {
            const auto& arc = **it;
            if (!arc.segment && !arc.length) continue;
            auto append = [&](const Point& p, double offset) {
                if (order.bill && ++samples>1000000)
                    throw base::Diagnostic{"ENV",0,"route","too_many_samples"};
                const auto mm = static_cast<std::uint32_t>(accumulated+offset+.5);
                const double width=order.bill && arc.segment ? arc.segment->width[0] : 0.;
                if (mm>out.length()) out.marks.push_back({p,mm,width,
                    arc.segment ? static_cast<std::uint32_t>(arc.segment->flags) : 0u,
                    arc.segment ? static_cast<std::uint32_t>(arc.segment->lanes) : 0u});
                else out.marks.back().xyz = p;
            };
            if (arc.segment) trace(arc,order.bill.has_value(),append);
            else append(nodes_[arc.next].point,arc.length);
            accumulated += arc.length;
            out.legs.push_back({*arc.room,out.length(),!arc.segment,arc.link,!arc.reverse});
        }
        out.metres = accumulated/1000.;
        return out;
    }
};
} // namespace

base::Result<model::RoadSurvey> road_survey(const Catalog& catalog) {
    try { return Graph{}.survey(catalog); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::TrafficNetwork> traffic_network(const Catalog& catalog,const std::string& closed,
                                                     bool parking,bool slides) {
    try { return Graph{}.traffic(catalog,closed,parking,slides); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::RoadField> road_field(const Catalog& catalog,const std::string& to,
                                         const std::string& closed) {
    try { return Graph{}.field(catalog,to,closed); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::RoadField> minor_road_field(const Catalog& catalog,const std::string& to,
                                               const std::string& closed) {
    try { return Graph{}.field(catalog,to,closed,true); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::DepotMap::OilCosts> oil_costs(const Catalog& catalog,const std::string& closed) {
    try { return Graph{}.fuel_tariffs(catalog,closed); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::DepotMap::Costs> depot_costs(const Catalog& catalog,const std::string& closed) {
    try { return Graph{}.tariffs(catalog,closed); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<model::Itinerary> plan(const Catalog& catalog, const model::Order& order,
                                   std::uint64_t edition) {
    try { return Graph{}.build(catalog,order,edition); }
    catch (const base::Diagnostic& d) { return d; }
}

base::Result<std::uint64_t> edition_key(const ports::IReadStore& store) {
    const std::string path = "merchandise.sch";
    auto file = store.open(path);
    ports::ByteBuffer bytes;
    if (!file || ports::read_all(*file,65536,bytes)!=ports::IoError::none || bytes.empty())
        return base::Diagnostic{path,0,"edition","missing_or_invalid"};
    Fingerprint key;
    key.field(path);
    for (auto byte : bytes) key.byte(byte);
    return key.value();
}
} // namespace reht2::assets
