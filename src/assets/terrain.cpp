#include <reht2/assets/terrain.hpp>
#include <reht2/assets/roam.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::assets {
namespace {
using namespace model;
constexpr unsigned tile=257, bytes=2*tile*tile;
constexpr unsigned pixels=512;
constexpr float ratio=float(pixels)/float(Terrain::span);
std::string file(unsigned n) { return "env/terrain"+std::to_string(n)+".raw"; }

// The middle tile spans the valley. The two opposite corner squares are
// split diagonally. Index the source before taking the local remainders.
unsigned source(unsigned x,unsigned y) {
    const auto a=x/tile,b=y/tile;
    if (a+b!=2) return 2;
    if ((a==0 && y%tile>=x%tile) || (b==0 && x%tile>=y%tile)) return 1;
    return 0;
}

// A lightweight ground colour map for unlit ES 2.0. Use the actual profile
// for slope and shoreline, and the WAY centre lines for the dirt tracks.
Material surface(const Terrain& grid,const formats::Room& room,std::optional<double> water) {
    Material land;
    land.name="valley";
    land.width=land.height=pixels;
    land.rgba.resize(4*pixels*pixels);
    std::vector<std::uint8_t> road(pixels*pixels);
    for (const auto& segment:room.segments) {
        if (segment.points.size()<2) continue;
        double length=0;
        for (std::size_t i=1;i<segment.points.size();++i) {
            const auto& p=segment.points[i]; const auto& q=segment.points[i-1];
            length+=std::hypot(p[0]-q[0],p[1]-q[1]);
        }
        const unsigned samples=static_cast<unsigned>(std::clamp(length*.5,1.,2048.));
        for (unsigned i=0;i<=samples;++i) {
            const auto t=double(i)/samples;
            const auto p=lane(segment,t);
            const auto u=(p.x-Terrain::west)*ratio-.5,v=(p.y-Terrain::south)*ratio-.5;
            if (!(u>=-5 && u<pixels+5 && v>=-5 && v<pixels+5)) continue;
            const double r=std::clamp((segment.width[0]*(1.-t)+segment.width[1]*t)*ratio*.5,.65,3.);
            for (int j=int(v)-4;j<=int(v)+4;++j) for (int k=int(u)-4;k<=int(u)+4;++k) {
                if (k<0 || j<0 || k>=int(pixels) || j>=int(pixels)) continue;
                auto& strength=road[unsigned(j)*pixels+unsigned(k)];
                const auto edge=std::clamp(r+.5-std::hypot(u-k,v-j),0.,1.);
                strength=std::max(strength,static_cast<std::uint8_t>(255*edge));
            }
        }
    }
    unsigned seed=111;
    for (unsigned j=0;j<pixels;++j) for (unsigned i=0;i<pixels;++i) {
        const double x=Terrain::west+(i+.5)/ratio,y=Terrain::south+(j+.5)/ratio;
        const auto z=*grid.height(x,y);
        const auto dx=grid.height(x+6,y).value_or(z)-grid.height(x-6,y).value_or(z);
        const auto dy=grid.height(x,y+6).value_or(z)-grid.height(x,y-6).value_or(z);
        const auto stone=std::clamp(std::hypot(dx,dy)*.26-.2,0.,1.);
        const auto n=j*pixels+i;
        const auto path=road[n]/255.;
        seed=1664525u*seed+1013904223u;
        const double light=std::clamp(1.+.046*(dx-dy),.58,1.28);
        const double noise=double(seed>>27)-15.;
        const bool beach=water && z<*water+1.6;
        const double sand=beach ? 1. : path;
        const double rgb[]={100.+stone*33+sand*70,119.+stone*8+sand*30,66.+stone*48+sand*36};
        for (unsigned k=0;k<3;++k)
            land.rgba[n*4+k]=static_cast<std::uint8_t>(std::clamp(light*rgb[k]+noise,0.,255.));
        land.rgba[n*4+3]=255;
    }
    return land;
}
} // namespace

base::Result<TerrainPtr> terrain(const std::array<base::ByteView,3>& src) {
    for (unsigned i=0;i<src.size();++i)
        if (!src[i].data || src[i].size!=bytes)
            return base::Diagnostic{file(i),0,"grid","invalid_size"};
    auto result=std::make_shared<Terrain>();
    for (unsigned i=0;i<Terrain::stride;++i) for (unsigned j=0;j<Terrain::stride;++j) {
        const auto x=4*i,y=4*j;
        const auto& src_tile=src[source(x,y)];
        const auto offset=2*((x%tile)*tile+y%tile);
        base::Reader sample({src_tile.data+offset,2});
        result->heights[i*Terrain::stride+j]=static_cast<float>(424.9+100.*sample.u16_le().value()/65535.);
    }
    return TerrainPtr(std::move(result));
}

base::Result<TerrainPtr> terrain(const ports::IReadStore& store) {
    std::array<ports::ByteBuffer,3> data;
    std::array<base::ByteView,3> src{};
    for (unsigned i=0;i<src.size();++i) {
        auto f=store.open(file(i));
        if (!f || ports::read_all(*f,bytes,data[i])!=ports::IoError::none)
            return base::Diagnostic{file(i),0,"grid","cannot_read"};
        src[i]={data[i].data(),data[i].size()};
    }
    return terrain(src);
}

unsigned append_terrain(Scene& scene,const Terrain& grid,const formats::Room& room,std::optional<double> water) {
    Mesh land;
    land.material=static_cast<unsigned>(scene.materials.size());
    scene.materials.push_back(surface(grid,room,water));
    constexpr auto count=Terrain::side;
    static_assert(Terrain::stride*Terrain::stride<=65536);
    land.vertices.reserve(grid.heights.size());
    land.indices.reserve(count*count*6);
    auto point=[&](unsigned i,unsigned j,double z) {
        return Vertex{{float(Terrain::west+i*Terrain::spacing)-scene.origin[0],
                       float(Terrain::south+j*Terrain::spacing)-scene.origin[1],float(z)-scene.origin[2]},
                      {float(i)/count,float(j)/count}};
    };
    land.center=point(count/2,count/2,450).position;
    for (unsigned j=0;j<=count;++j) for (unsigned i=0;i<=count;++i) {
        land.vertices.push_back(point(i,j,grid.at(i,j)));
        if (i==count || j==count) continue;
        const auto a=static_cast<std::uint16_t>(j*Terrain::stride+i);
        const auto b=static_cast<std::uint16_t>(a+1);
        const auto c=static_cast<std::uint16_t>(a+Terrain::stride);
        const auto d=static_cast<std::uint16_t>(c+1);
        if (Terrain::crossed(i,j)) land.indices.insert(land.indices.end(),{a,b,c,b,d,c});
        else land.indices.insert(land.indices.end(),{a,b,d,a,d,c});
    }
    scene.meshes.push_back(std::move(land));
    if (water) {
        Mesh lake;
        lake.material=static_cast<unsigned>(scene.materials.size());
        Material blue; blue.name="lake"; blue.rgba={46,102,125,255};
        scene.materials.push_back(std::move(blue));
        lake.center=point(count/2,count/2,*water).position;
        lake.vertices={point(0,0,*water),point(count,0,*water),point(count,count,*water),point(0,count,*water)};
        lake.indices={0,1,2,0,2,3};
        scene.meshes.push_back(std::move(lake));
    }
    return count*count*2+(water ? 2 : 0);
}

} // namespace reht2::assets
