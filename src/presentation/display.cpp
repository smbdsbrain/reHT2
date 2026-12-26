#include <reht2/presentation/display.hpp>

#include <reht2/model/terrain.hpp>
#include <algorithm>
#include <cmath>
#include <queue>

namespace reht2::presentation {
using namespace model;
namespace {
Matrix product(const Matrix& a,const Matrix& b) {
    Matrix result{};
    for (unsigned j=0;j<4;++j) for (unsigned i=0;i<4;++i)
        for (unsigned k=0;k<4;++k) result[4*j+i]+=a[4*k+i]*b[4*j+k];
    return result;
}
Matrix place(float x,float y,float z,float heading) {
    const auto c=std::cos(heading),s=std::sin(heading);
    return {c,s,0,0,-s,c,0,0,0,0,1,0,x,y,z,1};
}
void halve(Material& m) {
    const auto w=std::max(1u,m.width/2),h=std::max(1u,m.height/2);
    std::vector<std::uint8_t> pixels(4*w*h);
    for (unsigned y=0;y<h;++y) for (unsigned x=0;x<w;++x) {
        // Include the last row/column for odd sizes. Average colour by opacity
        // so the transparent part of a sign never darkens its edge.
        unsigned sum[3]{},alpha=0,n=0;
        for (unsigned j=y*m.height/h;j<(y+1)*m.height/h;++j)
            for (unsigned i=x*m.width/w;i<(x+1)*m.width/w;++i) {
                auto p=m.rgba.data()+4*(j*m.width+i);
                for (unsigned c=0;c<3;++c) sum[c]+=unsigned(p[c])*p[3];
                alpha+=p[3];
                ++n;
            }
        auto dst=pixels.data()+4*(y*w+x);
        for (unsigned c=0;c<3;++c) dst[c]=static_cast<std::uint8_t>((sum[c]+alpha/2)/std::max(1u,alpha));
        dst[3]=static_cast<std::uint8_t>((alpha+n/2)/n);
    }
    m.width=w; m.height=h; m.rgba=std::move(pixels);
}
// The same sampled vertices form the full checkerboard and the fan at
// distance. Both keep every sample along the four edges, even at mixed LOD.
constexpr unsigned patch=16;
constexpr float half_diagonal=177.f; // half of a 250 m tile, rounded up
void split_ground(Scene& scene,std::size_t index) {
    const auto src=std::move(scene.meshes[index]);
    static_assert(Terrain::side%patch==0 && Terrain::spacing*patch==250.);
    constexpr unsigned edge=patch+1;
    for (unsigned y=0;y<Terrain::side;y+=patch) for (unsigned x=0;x<Terrain::side;x+=patch) {
        Mesh fine,far;
        fine.material=far.material=src.material;
        const auto vertex=[&](unsigned i,unsigned j) {
            return src.vertices[(j+y)*Terrain::stride+i+x];
        };
        fine.center=far.center=vertex(patch/2,patch/2).position;
        fine.vertices.reserve(edge*edge);
        fine.indices.reserve(patch*patch*6);
        for (unsigned j=0;j<=patch;++j) for (unsigned i=0;i<=patch;++i) {
            fine.vertices.push_back(vertex(i,j));
            if (i==patch || j==patch) continue;
            const auto a=std::uint16_t(j*edge+i),b=std::uint16_t(a+1);
            const auto c=std::uint16_t(a+edge),d=std::uint16_t(c+1);
            if (Terrain::crossed(i+x,j+y)) fine.indices.insert(fine.indices.end(),{a,b,c,b,d,c});
            else fine.indices.insert(fine.indices.end(),{a,b,d,a,d,c});
        }
        far.vertices.reserve(4*patch+1);
        far.vertices.push_back(vertex(patch/2,patch/2));
        for (unsigned i=0;i<patch;++i) far.vertices.push_back(vertex(i,0));
        for (unsigned i=0;i<patch;++i) far.vertices.push_back(vertex(patch,i));
        for (unsigned i=0;i<patch;++i) far.vertices.push_back(vertex(patch-i,patch));
        for (unsigned i=0;i<patch;++i) far.vertices.push_back(vertex(0,patch-i));
        for (unsigned i=1;i<=4*patch;++i)
            far.indices.insert(far.indices.end(),{0,std::uint16_t(i),std::uint16_t(i%(4*patch)+1)});
        if (!x && !y) scene.meshes[index]=std::move(fine);
        else scene.meshes.push_back(std::move(fine));
        scene.meshes.push_back(std::move(far));
    }
}
constexpr unsigned kinds=unsigned(TrailKind::count);
}

std::optional<Upload> fit_textures(Scene& scene,std::uint64_t bytes,unsigned edge) {
    if (edge<8) return {};
    Upload actual;
    using Item=std::pair<std::size_t,std::size_t>;
    std::priority_queue<Item> pool;
    std::uint64_t minimum=0;
    for (std::size_t i=0;i<scene.materials.size();++i) {
        const auto& m=scene.materials[i];
        if (!m.width || !m.height || m.width>2048 || m.height>2048 ||
            m.rgba.size()!=4ull*m.width*m.height) return {};
        actual.before+=m.rgba.size();
        // Small textures include the HUD palette and thin lights.
        auto w=m.width,h=m.height;
        if (w>8 && h>8) pool.emplace(m.rgba.size(),i);
        while (w>8 && h>8) { w/=2; h/=2; }
        minimum+=4ull*w*h;
    }
    actual.after=actual.before;
    if (bytes && minimum>bytes) return {};
    if (edge<2048) {
        pool={};
        for (std::size_t i=0;i<scene.materials.size();++i) {
            auto& m=scene.materials[i];
            const auto original=m.rgba.size();
            while (m.width>8 && m.height>8 && std::max(m.width,m.height)>edge) {
                halve(m);
                ++actual.reduced;
            }
            actual.after-=original-m.rgba.size();
            if (m.width>8 && m.height>8) pool.emplace(m.rgba.size(),i);
        }
    }
    while (bytes && actual.after>bytes) {
        auto [size,i]=pool.top();
        pool.pop();
        auto& m=scene.materials[i];
        halve(m);
        actual.after-=size-m.rgba.size();
        ++actual.reduced;
        if (m.width>8 && m.height>8) pool.emplace(m.rgba.size(),i);
    }
    return actual;
}

Finish finish(std::string_view name) {
    std::string n(name);
    for (auto& ch:n) if (ch>='A' && ch<='Z') ch=char(ch+32);
    const auto has=[&](const char* s){return n.find(s)!=n.npos;};
    if (n=="lake" || has("refl_water") || has("bump_water")) return Finish::water;
    if (has("glass") || has("_window") || has("vitrin") || has("chrome") || has("mirrorface")) return Finish::glass;
    if (has("kabine") || has("_body") || has("kapot") || has("_metalic")) return Finish::paint;
    return Finish::plain;
}

void RoadEffects::add(Particle p) {
    p.remaining=p.life;
    const auto k=unsigned(p.kind);
    const auto slot=emitted_[k]++%(capacity/kinds);
    particles_[slot*kinds+k]=p;
}
unsigned RoadEffects::live() const noexcept {
    return unsigned(std::count_if(particles_.begin(),particles_.end(),[](const auto& p){return p.remaining;}));
}
void RoadEffects::step(const TripState& before,const TripState& s,const WeatherFrame* sky,bool loose,bool wet) {
    if (s.drive.tick==before.drive.tick) return;
    if (s.drive.tick<before.drive.tick || std::hypot(s.x-before.x,s.y-before.y)>8.) { *this={}; return; }
    const auto wind=sky && !sky->shelter ? float(sky->wind) : 0.f;
    for (auto& p:particles_) if (p.remaining && --p.remaining && p.kind!=TrailKind::rubber) {
        p.x+=p.vx/hz; p.y+=p.vy/hz; p.z+=p.vz/hz;
        if (p.kind==TrailKind::spark || p.kind==TrailKind::spray) p.vz-=9.81f/hz;
        else { p.vx+=wind*.18f/hz; p.vy*=.994f; }
    }
    const auto tick=s.drive.tick;
    const auto speed=std::abs(s.drive.speed_m_s);
    const auto c=std::cos(s.yaw),sn=std::sin(s.yaw);
    const auto ox=[&](double back,double left){return s.x-c*back-sn*left;};
    const auto oy=[&](double back,double left){return s.y-sn*back+c*left;};
    auto seed=static_cast<unsigned>(tick);
    const auto noise=[&]() {
        seed=1664525u*seed+1013904223u;
        return float(seed>>16)/32768.f-1.f;
    };
    if (s.drive.rpm>400 && !s.drive.ignition_off && !(tick%12))
        add({TrailKind::fumes,ox(2.9,-.85),oy(2.9,-.85),s.z-.27,
             float(-1.3*c)+noise()*.3f,float(-1.3*sn)+noise()*.3f,.6f,0,.24f,102});
    if (s.events&impact) {
        const auto end=s.blocked_direction<0 ? 2.8 : -2.8;
        for (int i=0;i<12;++i)
            add({TrailKind::spark,ox(end,noise()),oy(end,noise()),s.z,noise()*3,noise()*3,2+noise()*2,0,.055f,51});
    }
    if (speed<1 || !s.contacts) { track_=0; return; }
    const auto travel=std::hypot(s.x-before.x,s.y-before.y);
    const bool sliding=(s.braking && speed>3) || (speed>11 && std::abs(s.steering)>.28);
    track_=sliding ? track_+travel : 0;
    const bool mark=track_>=.6;
    for (unsigned i=2;i<4;++i) {
        const auto& tyre=s.wheels[i];
        if (!tyre.contact) continue;
        const double left=wheel_y(i);
        const auto dx=ox(half_base,left),dy=oy(half_base,left);
        if (mark) {
            const auto back=std::copysign(track_*.5,s.drive.speed_m_s);
            add({TrailKind::rubber,dx-c*back,dy-sn*back,tyre.height+.032,0,0,0,float(s.yaw),float(track_+.035),600});
        }
        if ((wet || loose) && !(tick%6)) {
            const auto v=std::clamp(s.drive.speed_m_s,-12.,12.)*.32;
            const auto lateral=left*(wet ? 2. : 1.);
            add({wet ? TrailKind::spray : TrailKind::dust,dx,dy,tyre.height+.16,
                 float(-c*v-sn*lateral)+noise()*.3f,float(-sn*v+c*lateral)+noise()*.3f,
                 wet ? 2.6f+noise()*.45f : .52f+noise()*.2f,0,wet ? .12f : .35f,wet ? 62u : 170u});
        }
    }
    if (mark) track_=0;
}

Camera rear_camera(const TruckRig& rig,const TripState& s,int side) {
    const auto c=std::cos(s.yaw),sn=std::sin(s.yaw);
    const auto reach=side*(std::max(1.,rig.width*.5)+.2);
    const auto front=std::max(.45,rig.front-1.05);
    const auto x=s.x+front*c-reach*sn,y=s.y+front*sn+reach*c;
    const auto z=s.z+std::max(1.2,rig.height*.45);
    const auto yaw=s.yaw-.22*side;
    return {{float(x),float(y),float(z)},
            {float(x-20*std::cos(yaw)),float(y-20*std::sin(yaw)),float(z-1.85-20*s.pitch)},side ? 48.f : 34.f};
}

void RoadDisplay::prepare(Scene& scene,Display prefs) {
    prefs_=prefs;
    valley_.reset();
    tiles_=scene.meshes.size();
    for (std::size_t i=0;i<tiles_;++i) {
        const auto& m=scene.meshes[i];
        if (m.vertices.size()==Terrain::stride*Terrain::stride && scene.materials.at(m.material).name=="valley") {
            valley_=i;
            split_ground(scene,i);
            break;
        }
    }
    world_=scene.meshes.size();
    water_.reset();
    materials_.clear();
    for (const auto& m:scene.materials)
        materials_.push_back((prefs.effects&2) ? finish(m.name) : Finish::plain);
    for (const auto& m:scene.meshes) if (materials_.at(m.material)==Finish::water && !m.vertices.empty()) {
        const auto z=m.vertices.front().position[2];
        if (std::all_of(m.vertices.begin(),m.vertices.end(),[&](const auto& v){
                return std::abs(v.position[2]-z)<.12f;})) water_=z;
    }
    first_=limit_=world_;
    if (!(prefs.effects&1)) return;
    constexpr unsigned color[]={0x222128,0xbe9a72,0x737886,0xffb835,0xc0e4fa};
    const auto base=static_cast<unsigned>(scene.materials.size());
    for (unsigned i=0;i<kinds;++i) {
        Material m;
        m.name="effect"; m.pass=Pass::transparent;
        m.width=m.height=16;
        m.rgba.clear();
        for (int j=0;j<16;++j) for (int k=0;k<16;++k) {
            for (int shift:{16,8,0}) m.rgba.push_back(static_cast<std::uint8_t>(color[i]>>shift));
            const float edge=std::max(0.f,1.f-std::hypot(float(j)-7.5f,float(k)-7.5f)/8);
            const float alpha=!i ? (j==3 || j==12 ? 66.f : 135.f) : std::sqrt(edge)*(i==3 ? 255.f : 120.f);
            m.rgba.push_back(static_cast<std::uint8_t>(alpha));
        }
        scene.materials.push_back(std::move(m));
    }
    for (unsigned j=0;j<RoadEffects::capacity;++j) {
        Mesh mesh;
        mesh.material=base+j%kinds;
        mesh.vertices={{{-.5f,-.5f,0},{0,0}},{{.5f,-.5f,0},{1,0}},{{.5f,.5f,0},{1,1}},{{-.5f,.5f,0},{0,1}}};
        mesh.indices={0,1,2,0,2,3,2,1,0,3,2,0};
        scene.meshes.push_back(std::move(mesh));
    }
    limit_=scene.meshes.size();
}

std::size_t RoadDisplay::count(Finish kind) const noexcept {
    return static_cast<std::size_t>(std::count(materials_.begin(),materials_.end(),kind));
}

Views RoadDisplay::compose(TruckFrame& f,const Scene& scene,const TruckRig& rig,const TripState& s,
                           const WeatherFrame* sky,int width,int height,bool cabin,bool overlay) const {
    Views result;
    auto& frame=f.frame;
    const auto far=prefs_.range();
    frame.fog_end=sky ? std::min(frame.fog_end,far) : far;
    frame.fog_start=std::min(frame.fog_start,frame.fog_end*.8f);
    frame.phase=float(s.drive.tick%14400)/hz;
    auto& list=frame.commands;
    const auto material_count=scene.materials.size();
    std::vector<Finish> surfaces=materials_;
    if (prefs_.effects&2) {
        for (auto i=surfaces.size();i<material_count;++i) surfaces.push_back(finish(scene.materials[i].name));
    }
    list.erase(std::remove_if(list.begin(),list.end(),[&](Command& cmd){
        const auto i=cmd.mesh;
        if (valley_ && (i==*valley_ || (i>=tiles_ && i<world_))) {
            const auto& tile=scene.meshes[i];
            const auto distance=std::hypot(s.x-scene.origin[0]-tile.center[0],s.y-scene.origin[1]-tile.center[1]);
            const bool coarse=i!=*valley_ && (i-tiles_)%2==0;
            if (distance>far+half_diagonal+125. || coarse!=(distance>half_diagonal+.58*far)) return true;
            ++result.ground[unsigned(coarse)];
            result.ground[2]+=unsigned(tile.indices.size()/3);
        }
        if (i<first_ || i>=limit_) {
            if (cmd.material<surfaces.size() && !cmd.unlit) cmd.finish=unsigned(surfaces[cmd.material]);
            return false;
        }
        const auto& p=effects.particles()[i-first_];
        if (!p.remaining) return true;
        const float fraction=float(p.remaining)/float(p.life);
        auto model=place(float(p.x-scene.origin[0]),float(p.y-scene.origin[1]),float(p.z-scene.origin[2]),p.direction);
        if (p.kind==TrailKind::rubber) {
            model[0]*=p.length; model[1]*=p.length; model[4]*=.23f; model[5]*=.23f;
        } else {
            const float size=p.length*(p.kind==TrailKind::spark ? 1.f : 2.8f-1.8f*fraction);
            const auto view=std::atan2(float(s.y-std::sin(s.yaw)*8-p.y),float(s.x-std::cos(s.yaw)*8-p.x));
            model[0]=-std::sin(view)*size; model[1]=std::cos(view)*size;
            model[4]=model[5]=0; model[6]=size;
            cmd.unlit=p.kind==TrailKind::spark;
        }
        cmd.opacity=std::min(1.f,fraction*3);
        f.transforms.at(i)=product(frame.clip,model);
        cmd.depth=f.transforms[i][15];
        if (prefs_.mirrors || water_) f.instances.push_back({i,model});
        return false;
    }),list.end());
    const auto translucent=std::find_if(list.begin(),list.end(),[](auto& c){return c.pass==Pass::transparent;});
    std::stable_sort(translucent,list.end(),[](auto& a,auto& b){return a.depth>b.depth;});
    if (width<160 || height<120 || overlay) return result;
    const bool mirrors=cabin && prefs_.mirrors;
    const bool water=water_ && s.z>scene.origin[2]+*water_;
    if (!mirrors && !water) return result;
    // Keep only scenery and world-space instances. UI and the inside of the
    // truck never become part of a reflected scene.
    std::vector<const Matrix*> local(scene.meshes.size());
    for (const auto& b:f.instances) local.at(b.mesh)=&b.transform;
    std::vector<const Command*> active(scene.meshes.size());
    for (auto& cmd:list) active.at(cmd.mesh)=&cmd;
    const auto prepare=[&](TruckFrame& pass,bool exterior) {
        auto& dst=pass.frame;
        dst.sky=frame.sky; dst.tint=frame.tint; dst.fog_end=frame.fog_end; dst.fog_start=frame.fog_start;
        dst.weather=frame.weather;
        if (dst.weather) {
            dst.weather->rain=0;
            dst.weather->lights=Beam::off;
        }
        pass.transforms.assign(scene.meshes.size(),dst.clip);
        auto& out=dst.commands;
        out.erase(std::remove_if(out.begin(),out.end(),[&](auto& cmd){
            const auto i=cmd.mesh;
            if (i<world_) return !active[i] || surfaces[cmd.material]==Finish::water;
            if (exterior && !rig.outside.empty() && i>=rig.outside.front().mesh && i<=rig.outside.back().mesh)
                return false;
            if (!local[i] || !active[i]) return true;
            pass.transforms[i]=product(dst.clip,*local[i]);
            cmd.unlit=active[i]->unlit;
            cmd.opacity=active[i]->opacity;
            cmd.world_z=(*local[i])[14];
            cmd.moving=true;
            return false;
        }),out.end());
        if (exterior && !rig.outside.empty()) {
            TruckPose pose{s.x,s.y,s.z-rig.radius-ride,s.yaw,s.steering};
            const unsigned flags=(s.braking ? VisualModel::brake : 0u)|(s.drive.gear==0 ? VisualModel::reverse : 0u)|
                (sky && sky->lights!=Beam::off ? VisualModel::running : 0u);
            show_driver(pass,scene,rig,pose,s.drive.position_m,true,flags);
            for (auto& cmd:out) if (cmd.mesh>=rig.outside.front().mesh && cmd.mesh<=rig.outside.back().mesh) {
                cmd.world_z=float(s.z-scene.origin[2]); cmd.moving=true;
            }
        }
        dst.reflected=true;
    };
    if (water) {
        auto& r=result.reflection.emplace();
        r.frame=collect(scene,{float(s.x-scene.origin[0]),float(s.y-scene.origin[1]),2*(*water_)-float(s.z-scene.origin[2])},
                              {float(std::cos(s.yaw)),float(std::sin(s.yaw)),0});
        auto flip=place(0,0,2*(*water_),0);
        flip[10]=-1;
        r.frame.clip=product(frame.clip,flip);
        r.frame.plane=*water_;
        prepare(r,true);
        frame.water_image=true;
    }
    if (mirrors) {
        const int h=height/6,w=prefs_.mirrors==1 ? width/3 : width/6;
        for (int i=0;i<int(prefs_.mirrors);++i) {
            Inset rear;
            rear.side=prefs_.mirrors==1 ? 0 : (i ? -1 : 1);
            rear.width=w; rear.height=h;
            rear.left=rear.side==0 ? (width-w)/2 : (i ? width-w-8 : 8);
            rear.bottom=height-h-(rear.side==0 ? 9 : height/5);
            rear.camera=rear_camera(rig,s,rear.side);
            rear.view.frame=project(scene,rear.camera,float(w)/float(h)).value();
            auto& projection=rear.view.frame.clip;
            for (unsigned k=0;k<16;k+=4) projection[k]=-projection[k];
            prepare(rear.view,rear.side!=0);
            result.mirrors.push_back(std::move(rear));
        }
    }
    return result;
}
} // namespace reht2::presentation
