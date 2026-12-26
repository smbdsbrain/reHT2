#include <reht2/presentation/chart.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::presentation {
namespace {
using namespace model;
constexpr int size=512;
constexpr unsigned background=0x10232f,outline=0x09131a,white=0xf5f2e4,teal=0x55dfbd,orange=0xffac37;
struct Canvas {
    Material ink;
    Canvas() {
        ink.width=size; ink.height=size;
        ink.rgba.resize(size*size*4,255);
        for (int i=0;i<size;++i) for (int j=0;j<size;++j)
            dot(i,j,i==0 || i==size-1 || j==0 || j==size-1 ? teal :
                (i%64==0 || j%64==0) ? 0x223946 : background);
    }
    void dot(int x,int y,unsigned color) {
        if (x<0 || y<0 || x>=size || y>=size) return;
        auto at=4u*unsigned((size-1-y)*size+x);
        for (unsigned j=0;j<3;++j) ink.rgba[at+j]=std::uint8_t(color>>(16-8*j));
    }
    void disc(int x,int y,int radius,unsigned color) {
        for (int dx=-radius;dx<=radius;++dx) for (int dy=-radius;dy<=radius;++dy)
            if (dx*dx+dy*dy<=radius*radius) dot(x+dx,y+dy,color);
    }
    void stroke(Projected a,Projected b,int radius,unsigned color) {
        const double dx=b.x-a.x,dy=b.y-a.y;
        const double span=std::max(std::abs(dx),std::abs(dy));
        if (!(span<=4096 && std::abs(a.x)<8192 && std::abs(a.y)<8192)) return;
        int n=std::max(1,int(std::ceil(span)));
        for (int i=0;i<=n;++i)
            disc(int(std::round(a.x+dx*i/n)),int(std::round(a.y+dy*i/n)),radius,color);
    }
    void pin(Projected p,Place kind) {
        const int x=int(p.x),y=int(p.y);
        disc(x,y,6,outline);
        unsigned color=kind==Place::store ? orange : kind==Place::town ? white :
                       kind==Place::fuel ? 0x55caff : kind==Place::repair ? teal : 0xe899e6;
        disc(x,y,4,color);
        if (kind==Place::repair || kind==Place::park) {
            for (int i=-2;i<=2;++i) {
                dot(x+i,y,background);
                if (kind==Place::repair) dot(x,y+i,background);
            }
        } else if (kind==Place::fuel) disc(x,y,2,background);
    }
};
} // namespace

Sheet append_chart(Scene& scene,const TravelMap& map,const RoadChart& chart,
                   const Trail& route,const TripState& s) {
    Sheet sheet;
    if (map.view()==MapView::hidden) return sheet;
    auto bounds=chart.atlas;
    for (unsigned i=0;i<2;++i) {
        auto margin=(bounds.high[i]-bounds.low[i])*.045;
        bounds.low[i]-=margin; bounds.high[i]+=margin;
    }
    sheet.area=map.frame(bounds,{s.x,s.y,s.z,s.yaw},size,size);
    if (!sheet.area.width) return {};
    Canvas canvas;
    const auto project=[&](RoadPoint p){return sheet.area.project({p.x,p.y,p.z});};
    const auto line=[&](const std::vector<RoadPoint>& pts,int radius,unsigned color) {
        for (std::size_t i=1;i<pts.size();++i)
            canvas.stroke(project(pts[i-1]),project(pts[i]),radius,color);
    };
    for (const auto& pts:chart.lines) line(pts,2,outline);
    for (const auto& pts:chart.lines) line(pts,1,0x88a1ac);
    sheet.roads=unsigned(chart.lines.size());
    if (!route.to.empty() && !route.path.empty()) line(route.path,2,orange);
    for (const auto& pin:chart.atlas.points) {
        if (!map.shown(pin.type) || pin.type==Place::name || pin.type==Place::number) continue;
        auto p=sheet.area.project(pin.at);
        if (!p.visible) continue;
        canvas.pin(p,pin.type);
        ++sheet.places;
    }
    if (!route.to.empty() && !route.path.empty()) {
        auto dest=project(route.path.back());
        if (dest.visible) {
            canvas.disc(int(dest.x),int(dest.y),8,white);
            canvas.disc(int(dest.x),int(dest.y),6,0xf05439);
            canvas.disc(int(dest.x),int(dest.y),2,white);
        }
    }
    // North and east are fixed in the world view and at 2x.
    for (int j=0;j<=9;++j) {
        canvas.dot(13,10+j,white); canvas.dot(19,10+j,white);
        canvas.dot(13+(6*j+4)/9,10+j,white);
    }
    sheet.paper=scene.meshes.size();
    auto& paper=scene.meshes.emplace_back();
    paper.material=std::uint32_t(scene.materials.size());
    scene.materials.push_back(std::move(canvas.ink));
    paper.vertices={{{-1,-1,0},{0,0}},{{1,-1,0},{1,0}},{{1,1,0},{1,1}},{{-1,1,0},{0,1}}};
    paper.indices={0,1,2,0,2,3};
    sheet.arrow=scene.meshes.size();
    auto& arrow=scene.meshes.emplace_back();
    arrow.material=std::uint32_t(scene.materials.size());
    Material m;
    m.width=2; m.rgba={4,15,20,255,255,245,200,255};
    scene.materials.push_back(std::move(m));
    for (int i=0;i<2;++i) {
        const float k=i?.73f:1.f,u=i?.75f:.25f,z=i?-.005f:0.f;
        for (auto v:{Vec3{19,0,z},Vec3{-13,13,z},Vec3{-7,0,z},Vec3{-13,-13,z}})
            arrow.vertices.push_back({{v[0]*k,v[1]*k,v[2]},{u,.5f}});
    }
    arrow.indices={0,1,2,0,2,3,4,5,6,4,6,7};
    return sheet;
}

bool Sheet::recenter(const TripState& s) const noexcept {
    return area.width && (std::abs(s.x-area.cx)*area.zoom>size*.33 ||
                           std::abs(s.y-area.cy)*area.zoom>size*.33);
}
void Sheet::update(TruckFrame& f,float aspect,const TripState& before,const TripState& now,double alpha,bool compact) const {
    if (!area.width || !(aspect>0)) return;
    const float h=std::min(compact ? .40f : .64f,(compact ? .49f : .9f)*aspect),w=h/aspect;
    const float x=1-w-.05f/aspect,y=1-h-.05f;
    f.transforms.at(paper)={w,0,0,0, 0,h,0,0, 0,0,1,0, x,y,-.92f,1};
    const auto lerp=[&](double a,double b){return a+alpha*(b-a);};
    auto p=area.project({lerp(before.x,now.x),lerp(before.y,now.y),now.z});
    auto yaw=lerp(before.yaw,now.yaw);
    const auto c=float(std::cos(yaw)),s=float(std::sin(yaw)),u=2*w/size,v=2*h/size;
    f.transforms.at(arrow)={c*u,s*v,0,0, -s*u,c*v,0,0, 0,0,1,0,
        x-w+float(p.x)*u,y+h-float(p.y)*v,-.94f,1};
    for (auto& command:f.frame.commands)
        if (command.mesh==paper || command.mesh==arrow) command.unlit=true;
}
} // namespace reht2::presentation
