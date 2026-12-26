#include <reht2/assets/station.hpp>
#include <reht2/assets/itinerary.hpp>
#include <reht2/formats/scene.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace reht2::assets {
namespace {
using namespace model;
using Node=formats::B3dNode;

[[noreturn]] void reject(const std::string& path,const char* why) {
    throw base::Diagnostic{path,0,"station",why};
}
template<class T> T take(base::Result<T> value) {
    if (auto* error=std::get_if<base::Diagnostic>(&value)) throw *error;
    return std::get<T>(std::move(value));
}

formats::B3d scene(const ports::IReadStore& source,const std::string& path) {
    const auto file=source.open(path);
    ports::ByteBuffer bytes;
    if (!file || ports::read_all(*file,8*1024*1024,bytes)!=ports::IoError::none)
        reject(path,"unreadable_scene");
    return take(formats::parse_barriers(path,{bytes.data(),bytes.size()},{}));
}

struct Bounds {
    double left=-1e6,right=1e6,bottom=-1e6,top=1e6;
    bool valid() const {
        return left<right && bottom<top && left>=-100 && right<=100 && bottom>=-100 && top<=100;
    }
};

// Intersect the inward half-spaces on the path to the specific action.
// Sibling branches can contain different visual or collision geometry.
Bounds bounds(const Node& root,unsigned action) {
    Bounds result;
    bool found=false;
    const auto walk=[&](auto&& self,const Node& n,Bounds box)->void {
        if (n.kind==9) {
            const auto& p=n.space;
            if (n.negative_only || p[2]!=0) box={};
            else if (p[0]==1 && !p[1]) box.left=std::max(box.left,-double(p[3]));
            else if (p[0]==-1 && !p[1]) box.right=std::min(box.right,double(p[3]));
            else if (p[1]==1 && !p[0]) box.bottom=std::max(box.bottom,-double(p[3]));
            else if (p[1]==-1 && !p[0]) box.top=std::min(box.top,double(p[3]));
            else box={};
        }
        if (n.kind==13 && n.action==action) {
            if (found || !box.valid() || n.argument) reject(root.name,"invalid_trigger");
            found=true;
            result=box;
        }
        for (const auto& c:n.children) self(self,c,box);
    };
    walk(walk,root,{});
    if (!found) reject(root.name,"missing_trigger");
    return result;
}

const Node& object(const formats::B3d& file,const std::string& key,unsigned type) {
    const Node* match=nullptr;
    for (const auto& n:file.roots) if (n.name==key && n.kind==type) {
        if (match) reject(key,"duplicate_object");
        match=&n;
    }
    if (!match) reject(key,"missing_object");
    return *match;
}

bool anchor(const std::string& name,bool pump) {
    std::string lower;
    for (const char v:name) lower+=v>='A' && v<='Z' ? static_cast<char>(v+32) : v;
    const auto i=lower.compare(0,5,"node_")==0 ? 5u : 0u;
    return pump ? lower.compare(i,6,"benzo_")==0 : lower.compare(i,4,"sto_")==0;
}

Station locate(const formats::B3d& file,const Node& link,const std::string& room,
               const RoadMap& map,const Bounds& box,bool pump) {
    const auto& m=object(file,link.references[0],24).space;
    const auto length=std::hypot(double(m[0]),double(m[1]));
    if (std::abs(length-1.)>.001 || std::abs(m[0]-m[4])>.001 || std::abs(m[1]+m[3])>.001 ||
        std::abs(m[2])>.001 || std::abs(m[5])>.001 || std::abs(m[8]-1.)>.001)
        reject(link.name,"invalid_transform");
    const auto x=(box.left+box.right)*.5,y=(box.bottom+box.top)*.5;
    Station station;
    station.room=room;
    station.centre={m[9]+m[0]*x+m[3]*y,m[10]+m[1]*x+m[4]*y,m[11]};
    station.c=m[0]/length;
    station.s=m[1]/length;
    station.half_x=(box.right-box.left)*.5;
    station.half_y=(box.top-box.bottom)*.5;
    station.pump=pump;
    double near=30.;
    for (const auto& r:map.way.rooms) if (r.name==room) for (const auto& pt:r.nodes) {
        if (!anchor(pt.name,pump)) continue;
        const auto d=std::hypot(pt.position[0]-m[9],pt.position[1]-m[10],pt.position[2]-m[11]);
        if (d<near) { near=d; station.node=pt.name; }
    }
    if (station.node.empty()) reject(room,"missing_station_node");
    return station;
}
} // namespace

model::ShopTable shop_table(const formats::ResourcePrices& prices) noexcept {
    ShopTable result;
    for (std::size_t j=0;j<option_resource.size();++j)
        result.prices[j]=j==10 ? prices.tyres_second : prices.first[option_resource[j]];
    return result;
}

base::Result<model::Stations> stations(const ports::IReadStore& source,const Catalog& catalog,
                                      const formats::StationStock* stock,const formats::ResourcePrices* prices) {
    try {
        Stations result;
        if (prices) result.table=shop_table(*prices);
        std::map<std::string,formats::OfferList> offers;
        std::set<std::string> used;
        if (stock) {
            if (stock->edition!=take(edition_key(source))) reject("stock","wrong_edition");
            for (const auto& row:stock->shops)
                if (row.available>option_mask || !offers.emplace(row.node,row).second) reject("stock","bad_offer");
        }
        const auto pump=bounds(object(scene(source,"COMMON/COMMON.B3D"),"AnmObj0004",5),14);
        for (const auto& map:catalog.maps) {
            bool needed=false;
            for (const auto& r:map.way.rooms) for (const auto& pt:r.nodes)
                if (anchor(pt.name,true) || anchor(pt.name,false)) needed=true;
            if (!needed) continue;
            const auto path=map.path.substr(0,map.path.size()-4)+".b3d";
            const auto file=scene(source,path);
            std::optional<Bounds> service;
            for (const auto& r:file.roots) if (r.kind==19) {
                const auto walk=[&](auto&& self,const Node& n)->void {
                    if (n.kind==18 && (n.references[1]=="STOS" || n.references[1]=="AnmObj0004")) {
                        const bool fuel=n.references[1]=="AnmObj0004";
                        if (!fuel && !service) service=bounds(object(file,"STOS",5),15);
                        auto site=locate(file,n,r.name,map,fuel ? pump : *service,fuel);
                        if (stock) {
                            const auto it=offers.find(site.node);
                            if (it==offers.end() || (fuel && it->second.available)) reject(site.node,"bad_stock");
                            site.available=it->second.available;
                            site.number=it->second.number;
                            used.insert(site.node);
                        }
                        if (result.sites.size()>=256) reject(path,"station_limit");
                        result.sites.push_back(std::move(site));
                    }
                    for (const auto& c:n.children) self(self,c);
                };
                walk(walk,r);
            }
        }
        if (result.sites.empty() || used.size()!=offers.size()) reject("ENV","incomplete_stations");
        return result;
    } catch (const base::Diagnostic& error) { return error; }
}

} // namespace reht2::assets
