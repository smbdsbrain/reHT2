#include <reht2/assets/provider.hpp>
#include <reht2/formats/rows.hpp>

#include <algorithm>
#include <utility>

namespace reht2::assets {
namespace {
using namespace model;
using formats::Row;

struct Course {
    RoadWindow ground;
    RoadChart chart;
    Scene scenery;
    VehicleLook look;
    VehicleSpec truck{};
    Contract contract;
};

class LocalStream final : public WorldSource {
public:
    explicit LocalStream(const Course& course):course_(course) {}
    base::Result<WorldFrame> load(const std::string& name,WorldOptions) override {
        auto road=std::make_shared<RoadWindow>(course_.ground);
        auto& cells=road->cells;
        const auto it=std::find_if(cells.begin(),cells.end(),[&](const auto& cell){return cell.name==name;});
        if (it==cells.end()) return base::Diagnostic{name,0,"area","unknown"};
        std::iter_swap(cells.begin(),it);
        WorldFrame frame{std::move(road),course_.scenery,1};
        for (const auto& m:frame.view.meshes) frame.triangles+=m.indices.size()/3;
        return frame;
    }
    std::size_t reads() const noexcept override { return 1; }
    std::size_t drops() const noexcept override { return 0; }
private:
    const Course& course_;
};

class Native final : public DriveProvider {
public:
    explicit Native(const ResourceSet& set);
    Catalog catalog() const override {
        Catalog c{};
        c.dataset_id=c.tech_key=data_.contract.road.dataset;
        c.vehicles.push_back(data_.truck);
        return c;
    }
    VehicleLook vehicle(const VehicleSpec&,unsigned,Selection) const override { return data_.look; }
    std::unique_ptr<WorldSource> stream(const Catalog&) const override {
        return std::make_unique<LocalStream>(data_);
    }
    RoadChart chart(const Catalog&) const override { return data_.chart; }
    base::Result<RoadBank> sounds() const override { return bank_.value_or(RoadBank{}); }
    const Contract* contract() const override { return &data_.contract; }
private:
    Course data_;
};

void chassis(Course& c,const Row& r) {
    r.size(16);
    auto& v=c.truck;
    v.key=v.name=r.token(0);
    v.body=Body::truck;
    v.mass_kg=float(r.number(1,100,100000));
    v.wheel_radius_m=float(r.number(2,100,1500))/1000;
    v.max_torque_nm=float(r.number(3,10,50000));
    v.brake_power_raw=float(r.number(4,100,1000000));
    v.final_drive=float(r.number(5,10,2000))/100;
    v.peak_rev_s=float(r.number(6,5,200));
    v.air_drag_raw=float(r.number(7,0,500))/100;
    v.capacity={double(r.number(8,1,100000)),double(r.number(9,1,10000))};
    v.tank_l=float(r.number(10,1,10000));
    v.full_load_s=float(r.number(11,10,1000000));
    v.num_gear_raw=4;
    v.ratios[0]=-float(r.number(12,1,10000))/100;
    for (unsigned i=2;i<=4;++i) {
        v.ratios[i]=float(r.number(i+11,1,10000))/100;
        if (i>2 && v.ratios[i]>=v.ratios[i-1]) r.fail("gear_order");
    }
    c.look.name=v.key;
    c.look.cockpit=v.key+"-cab";
}

void route(Course& c,const Row& road,const Row& goods,const Row& scenario,std::uint64_t key) {
    road.size(5);
    goods.size(8);
    scenario.size(6);
    auto& contract=c.contract;
    auto& t=contract.road;
    auto& item=contract.product;
    t.dataset=t.edition=contract.survey.dataset=key;
    t.from=scenario.token(0);
    t.to=scenario.token(1);
    if (t.from==t.to || t.from.size()>5 || t.to.size()>5) scenario.fail("invalid_stops");
    if (scenario.token(2)!=c.truck.key || scenario.token(3)!=goods.token(0)) scenario.fail("unknown_vehicle_or_goods");
    contract.seed=static_cast<unsigned>(scenario.number(4,0,1000000000));
    contract.opening=static_cast<std::uint64_t>(scenario.number(5,0,40000000))*1000000;
    item.key=goods.token(0);
    item.body=Body::truck;
    item.unit_kg=goods.number(1,1,100000);
    item.unit_m3=goods.number(2,1,1000000)/1000.;
    item.unit_value=goods.number(3,1,1000000);
    item.pricing=goods.number(4,0,1000)/1000.;
    item.resistance=goods.number(5,0,1000)/1000.;
    t.pricing=FreightDistances{double(goods.number(6,100,100000)),double(goods.number(7,100,100000))};
    const auto length=static_cast<unsigned>(road.number(2,100,3000));
    const auto mid=length*.5;
    const double w=road.number(3,4,50),z=road.number(4,-100,1000);
    const auto a=road.token(0),b=road.token(1);
    if (a==b) road.fail("duplicate_area");
    const double end=length;
    t.marks={{{0,0,z},0},{{mid,0,z},length*500},{{end,0,z},length*1000}};
    t.legs={{a,length*500,false},{b,length*1000,false}};
    t.receiver=ReceivingArea{{end,0,z},1,0,7.5,3,2,0,key,t.to};
    c.chart.atlas.low={-30,-35,z};
    c.chart.atlas.high={end+30,35,z};
    c.chart.atlas.points={{Place::store,0,t.from,{0,0,z}},{Place::store,2,t.to,{end,0,z}}};
    c.chart.lines={{{0,0,z},{mid,0,z},{end,0,z}}};
    contract.survey.anchors={0,2};
    for (unsigned i=0;i<2;++i) {
        const double left=i ? mid : -20.,right=i ? end+20. : mid;
        auto& cell=c.ground.cells.emplace_back();
        cell.name=i ? b : a;
        cell.id=i+1;
        const double side=i ? -w : w;
        cell.exits.push_back({i ? a : b,{mid,side,z-1},{mid,-side,z+5},2-i});
        const RoadPoint p{left,-w,z},q{right,-w,z},r{right,w,z},s{left,w,z};
        cell.faces={{p,q,r},{p,r,s}};
        cell.material={1,1};
        cell.walls={{p,q},{r,s},i ? Barrier{q,r} : Barrier{s,p}};
        auto& link=contract.survey.links.emplace_back();
        link.room=cell.name;
        link.a=i; link.b=i+1; link.width=2*w;
        link.marks={{t.marks[i].xyz,0},{t.marks[i+1].xyz,mid}};
    }
}

using Palette=std::map<std::string,unsigned>;
Palette palette(Course& c,const ResourceSet& set) {
    Palette ids;
    bool used=false;
    for (const auto& row:formats::rows("materials",set.contents.at("materials"),64)) {
        row.size(3);
        auto& m=c.scenery.materials.emplace_back();
        m.slot=static_cast<unsigned>(ids.size());
        m.name=row.token(0);
        if (!ids.emplace(m.name,m.slot).second) row.fail("duplicate_material");
        if (row.fields[1]=="texture") {
            if (used || !set.contents.count("texture")) row.fail("missing_or_duplicate_texture");
            used=true;
            const auto& file=set.contents.at("texture");
            auto decoded=formats::parse_texture("texture",{reinterpret_cast<const std::uint8_t*>(file.data()),file.size()},
                                                {"",0,file.size()},false);
            if (const auto* d=std::get_if<base::Diagnostic>(&decoded)) throw *d;
            auto& image=std::get<formats::Texels>(decoded);
            m.width=image.width;
            m.height=image.height;
            m.rgba=std::move(image.rgba);
            m.pass=static_cast<Pass>(row.number(2,0,2));
            continue;
        }
        m.width=m.height=2;
        m.repeat=true;
        m.rgba.clear();
        for (const unsigned col:{1u,2u,2u,1u}) {
            const auto rgb=static_cast<unsigned>(row.number(col,0,0xffffff,16));
            for (const unsigned shift:{16u,8u,0u}) m.rgba.push_back(static_cast<std::uint8_t>(rgb>>shift));
            m.rgba.push_back(255);
        }
    }
    if (!used && set.contents.count("texture")) throw base::Diagnostic{"texture",0,"material","unused"};
    c.look.exterior.scene.materials=c.look.cabin.scene.materials=c.scenery.materials;
    return ids;
}

void box(Scene& s,unsigned material,const Vec3& low,const Vec3& high) {
    auto& mesh=s.meshes.emplace_back();
    mesh.material=material;
    for (unsigned i=0;i<3;++i) mesh.center[i]=(low[i]+high[i])*.5f;
    // The corner index selects the high endpoint on each of the three axes.
    constexpr unsigned faces[][4]={{0,2,3,1},{4,5,7,6},{0,1,5,4},{2,6,7,3},{0,4,6,2},{1,3,7,5}};
    for (const auto& face:faces) {
        const auto base=static_cast<unsigned>(mesh.vertices.size());
        for (unsigned k=0;k<4;++k) {
            Vertex v{};
            for (unsigned axis=0;axis<3;++axis) v.position[axis]=face[k]&(1u<<axis) ? high[axis] : low[axis];
            v.uv={float(k==1 || k==2),float(k>=2)};
            mesh.vertices.push_back(v);
        }
        for (unsigned n:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(static_cast<std::uint16_t>(base+n));
    }
}

void geometry(Course& c,const Palette& ids,const std::string& text) {
    const auto end=float(c.contract.road.length())/1000;
    const auto w=float(c.ground.cells.front().faces[0][2].y);
    const float z=float(c.contract.road.marks.front().xyz[2]);
    for (const auto& r:formats::rows("geometry",text,512)) {
        const auto type=r.token(0);
        if (r.fields.size()<2) r.fail("missing_material");
        const auto it=ids.find(r.token(1));
        if (it==ids.end()) r.fail("unknown_material");
        if (type=="road") {
            r.size(2);
            box(c.scenery,it->second,{-20,-w,z-.3f},{end+20,w,z});
            continue;
        }
        r.size(8);
        Vec3 lo{},hi{};
        for (unsigned i=0;i<3;++i) {
            lo[i]=float(r.number(i+2,-500000,500000))/100;
            hi[i]=float(r.number(i+5,-500000,500000))/100;
            if (lo[i]>=hi[i]) r.fail("invalid_bounds");
        }
        if (type=="start" || type=="end") {
            if (type=="end") { lo[0]+=end; hi[0]+=end; }
            lo[2]+=z; hi[2]+=z;
            box(c.scenery,it->second,lo,hi);
            continue;
        }
        auto& model=type=="cab" ? c.look.cabin : c.look.exterior;
        unsigned part=VisualModel::body;
        if (type!="cab" && type!="body") part=static_cast<unsigned>(r.number(0,0,7));
        for (unsigned i=0;i<3;++i) {
            if (model.attachment.empty() || lo[i]<model.low[i]) model.low[i]=lo[i];
            if (model.attachment.empty() || hi[i]>model.high[i]) model.high[i]=hi[i];
        }
        box(model.scene,it->second,lo,hi);
        model.attachment.push_back(part);
        model.states.push_back(VisualModel::always);
        model.shared_material.push_back(false);
        model.triangles+=12;
        if (part<VisualModel::body) {
            if (model.mounted[part]) r.fail("duplicate_wheel");
            model.hubs[part]=model.scene.meshes.back().center;
            model.mounted[part]=true;
        }
    }
    if (!c.look.exterior.triangles || !c.look.cabin.triangles || c.scenery.meshes.empty())
        throw base::Diagnostic{"geometry",0,"scene","missing_model"};
}

Native::Native(const ResourceSet& set):DriveProvider(set) {
    const auto& files=set.contents;
    const auto line=[&](const char* key){return formats::rows(key,files.at(key)).front();};
    chassis(data_,line("vehicles"));
    route(data_,line("map"),line("economy"),line("scenario"),set.fingerprint);
    if (files.count("climate")) {
        const auto r=line("climate");
        r.size(7);
        auto& weather=data_.contract.climate.emplace();
        weather.key=set.fingerprint;
        auto& settings=weather.settings;
        settings.start_seconds=static_cast<unsigned>(r.number(0,0,86399));
        settings.days=static_cast<unsigned>(r.number(1,0,100));
        settings.fair=static_cast<unsigned>(r.number(2,0,100));
        for (auto& zone:weather.zones) for (unsigned cloud=0;cloud<2;++cloud) {
            zone.range[cloud]={SkyRange{22,160,.6},SkyRange{70,260,1}};
            for (unsigned hour=0;hour<4;++hour) {
                const auto rgb=static_cast<unsigned>(r.number(3+hour,0,0xffffff,16));
                auto& key=zone.color[cloud][hour];
                for (unsigned i=0;i<3;++i) {
                    const auto channel=((rgb>>(16-8*i))&255)/255.;
                    key.sky[i]=key.fog[i]=channel*(cloud ? .6 : 1.);
                    key.cloud[i]=key.ambient[i]=key.environment[i]=key.fog[i]*.72;
                    key.sun[i]=1;
                    key.moon[i]=.6;
                }
            }
        }
    }
    geometry(data_,palette(data_,set),files.at("geometry"));
}
}
std::unique_ptr<DriveProvider> native_provider(const ResourceSet& set) { return std::make_unique<Native>(set); }
} // namespace reht2::assets
