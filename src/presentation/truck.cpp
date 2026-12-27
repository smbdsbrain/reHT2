#include <reht2/presentation/sport.hpp>
#include <reht2/model/roam.hpp>

#include <algorithm>
#include <cmath>
#include <utility>
#include <string_view>

namespace reht2::presentation {
namespace {
using namespace model;

Matrix chain(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (unsigned j = 0; j < 4; ++j)
        for (unsigned i = 0; i < 4; ++i)
            for (unsigned k = 0; k < 4; ++k)
                out[j*4+i] += a[k*4+i]*b[j*4+k];
    return out;
}

Matrix pose(float x, float y, float z, float yaw = 0, float pitch = 0, float roll = 0) {
    const float a = std::cos(yaw), b = std::sin(yaw), c = std::cos(pitch), d = std::sin(pitch);
    const float e = std::cos(roll), f = std::sin(roll);
    return {a*c,b*c,d,0, -b*e-a*d*f,a*e-b*d*f,c*f,0, b*f-a*d*e,-a*f-b*d*e,c*e,0, x,y,z,1};
}

enum Paint : unsigned {
    black, rubber, steel, alloy, white, orange, gold, ochre, petrol, teal, cyan, glass,
    red, lamp, panel, mint, pale, ink, sun, brake
};
constexpr unsigned swatches[] = {
    0x101a24,0x29323a,0x596777,0xacb9bf,0xeaf0ed,0xe46c20,0xffac37,0x9f430f,
    0x143744,0x1f5866,0x387985,0x79a3ae,0xb51b18,0xffecb2,0x10232f,0x55dfbd,
    0xe7ede7,0x061117,0xffb345,0xff4234
};

class Painter {
public:
    explicit Painter(Scene& scene,const BitmapFont* font=nullptr) : scene_(scene),font_(font) {
        Material m;
        m.width = 32;
        m.rgba.resize(128);
        unsigned i = 0;
        for (const auto rgb : swatches) {
            for (unsigned shift : {16u,8u,0u}) m.rgba[i++] = static_cast<std::uint8_t>(rgb >> shift);
            m.rgba[i++] = 255;
        }
        palette_ = static_cast<std::uint32_t>(scene.materials.size());
        scene.materials.push_back(std::move(m));
    }

    std::size_t mesh() {
        auto& next = scene_.meshes.emplace_back();
        next.material = palette_;
        return scene_.meshes.size()-1;
    }

    void face(Vec3 a, Vec3 b, Vec3 c, Vec3 d, Paint color) {
        auto& m = scene_.meshes.back();
        const auto start = m.vertices.size();
        for (auto v : {a,b,c,d})
            m.vertices.push_back({v,{(static_cast<float>(color)+.5f)/32,.5f}});
        for (unsigned i : {0u,1u,2u,0u,2u,3u}) m.indices.push_back(static_cast<std::uint16_t>(start+i));
    }

    void box(float x, float y, float z, float l, float w, float h,
             Paint side, Paint top, Paint rear) {
        const float a=x-l/2, b=x+l/2, c=y-w/2, d=y+w/2, u=z-h/2, v=z+h/2;
        face({a,c,u},{a,c,v},{a,d,v},{a,d,u},rear);
        face({b,c,u},{b,d,u},{b,d,v},{b,c,v},side);
        face({a,c,u},{b,c,u},{b,c,v},{a,c,v},side);
        face({a,d,u},{a,d,v},{b,d,v},{b,d,u},side);
        face({a,c,v},{b,c,v},{b,d,v},{a,d,v},top);
        face({a,c,u},{a,d,u},{b,d,u},{b,c,u},rubber);
    }

    void block(float x,float y,float z,float l,float w,float h,Paint color) {
        box(x,y,z,l,w,h,color,color,color);
    }

    void rect(float x,float y,float w,float h,Paint color,float z=0) {
        face({x,y,z},{x+w,y,z},{x+w,y+h,z},{x,y+h,z},color);
    }

    void glyph(int ch, float x, float y, float scale, Paint color) {
        // Five columns, seven rows. The low bit is the top pixel.
        constexpr char like[]="A B  E    K MHO PCT  X          ";
        if (ch>=128 && ch<160 && like[ch-128]!=' ') ch=like[ch-128];
        const char* columns = nullptr;
        switch (ch) {
        case '0': columns = "\x3e\x51\x49\x45\x3e"; break;
        case '1': columns = "\x00\x42\x7f\x40\x00"; break;
        case '2': columns = "\x62\x51\x49\x49\x46"; break;
        case '3': columns = "\x22\x41\x49\x49\x36"; break;
        case '4': columns = "\x18\x14\x12\x7f\x10"; break;
        case '5': columns = "\x27\x45\x45\x45\x39"; break;
        case '6': columns = "\x3e\x49\x49\x49\x32"; break;
        case '7': columns = "\x01\x71\x09\x05\x03"; break;
        case '8': columns = "\x36\x49\x49\x49\x36"; break;
        case '9': columns = "\x26\x49\x49\x49\x3e"; break;
        case 'A': columns = "\x7e\x09\x09\x09\x7e"; break;
        case 'C': columns = "\x3e\x41\x41\x41\x22"; break;
        case 'D': columns = "\x7f\x41\x41\x22\x1c"; break;
        case 'G': columns = "\x3e\x41\x49\x49\x7a"; break;
        case 'I': columns = "\x00\x41\x7f\x41\x00"; break;
        case 'L': columns = "\x7f\x40\x40\x40\x40"; break;
        case 'O': columns = "\x3e\x41\x41\x41\x3e"; break;
        case 'P': columns = "\x7f\x09\x09\x09\x06"; break;
        case 'S': columns = "\x46\x49\x49\x49\x31"; break;
        case 'T': columns = "\x01\x01\x7f\x01\x01"; break;
        case 'U': columns = "\x3f\x40\x40\x40\x3f"; break;
        case 'W': columns = "\x3f\x40\x38\x40\x3f"; break;
        case 'Y': columns = "\x03\x04\x78\x04\x03"; break;
        case 'X': columns = "\x63\x14\x08\x14\x63"; break;
        case 'V': columns = "\x1f\x20\x40\x20\x1f"; break;
        case '.': columns = "\x00\x60\x60\x00\x00"; break;
        case '%': columns = "\x63\x13\x08\x64\x63"; break;
        case 160: columns = "\x14\x3e\x55\x55\x41"; break; // euro
        case '$': columns = "\x24\x2a\x7f\x2a\x12"; break;
        case '>': columns = "\x00\x41\x22\x14\x08"; break;
        case ':': columns = "\x00\x36\x36\x00\x00"; break;
        case '-': columns = "\x08\x08\x08\x08\x08"; break;
        case 'B': columns = "\x7f\x49\x49\x49\x36"; break;
        case 'E': columns = "\x7f\x49\x49\x49\x41"; break;
        case 'F': columns = "\x7f\x09\x09\x09\x01"; break;
        case 'H': columns = "\x7f\x08\x08\x08\x7f"; break;
        case 'K': columns = "\x7f\x08\x14\x22\x41"; break;
        case 'M': columns = "\x7f\x02\x0c\x02\x7f"; break;
        case 'R': columns = "\x7f\x09\x19\x29\x46"; break;
        case 'N': columns = "\x7f\x04\x08\x10\x7f"; break;
        case '/': columns = "\x60\x10\x08\x04\x03"; break;
        case '+': columns = "\x08\x08\x3e\x08\x08"; break;
        case '_': columns = "\x40\x40\x40\x40\x40"; break;
        case '?': columns = "\x02\x01\x51\x09\x06"; break;
        case 'J': columns = "\x20\x40\x41\x3f\x01"; break;
        case 'Q': columns = "\x3e\x41\x51\x21\x5e"; break;
        case 'Z': columns = "\x61\x51\x49\x45\x43"; break;
        case 129: columns = "\x7f\x49\x49\x49\x31"; break;
        case 131: columns = "\x7f\x01\x01\x01\x01"; break;
        case 132: columns = "\x60\x3e\x21\x3f\x60"; break;
        case 134: columns = "\x77\x08\x7f\x08\x77"; break;
        case 135: columns = "\x22\x41\x49\x49\x36"; break;
        case 136: columns = "\x7f\x20\x10\x08\x7f"; break;
        case 137: columns = "\x7e\x20\x11\x08\x7e"; break;
        case 139: columns = "\x40\x3e\x01\x01\x7f"; break;
        case 143: columns = "\x7f\x01\x01\x01\x7f"; break;
        case 147: columns = "\x07\x48\x48\x48\x3f"; break;
        case 148: columns = "\x1c\x22\x7f\x22\x1c"; break;
        case 150: columns = "\x3f\x20\x20\x3f\x60"; break;
        case 151: columns = "\x0f\x10\x10\x10\x7f"; break;
        case 152: columns = "\x7f\x40\x7f\x40\x7f"; break;
        case 153: columns = "\x3f\x20\x3f\x20\x7f"; break;
        case 154: columns = "\x01\x7f\x48\x48\x30"; break;
        case 155: columns = "\x7f\x48\x30\x00\x7f"; break;
        case 156: columns = "\x7f\x48\x48\x48\x30"; break;
        case 157: columns = "\x22\x41\x49\x49\x3e"; break;
        case 158: columns = "\x7f\x08\x3e\x41\x3e"; break;
        case 159: columns = "\x46\x29\x19\x09\x7f"; break;
        default: return;
        }
        for (int i=0;i<5;++i) for (int j=0;j<7;++j)
            if (columns[i] & (1<<j))
                rect(x+static_cast<float>(i)*scale,y+static_cast<float>(6-j)*scale,scale,scale,color,-.02f);
    }

    void text(const std::string& str,float x,float y,float size,Paint color,float limit) {
        for (std::size_t j=0;j<str.size() && x+5*size<=limit;++j) {
            unsigned ch=static_cast<unsigned char>(str[j]);
            if (ch>=128) {
                unsigned extra=ch<224 ? 1u : ch<240 ? 2u : 3u;
                ch&=63u>>extra;
                while (extra-- && j+1<str.size()) ch=(ch<<6)|(str[++j]&63);
            }
            if (font_ && font_->valid() && font_->width<=8 && font_->height<=12 &&
                (ch<128 || font_->code(ch)!='?')) {
                const auto id=font_->code(ch);
                const float advance=size*font_->advance[id];
                if (x+advance>limit) break;
                for (unsigned line=0;line<font_->height;++line) {
                    auto bits=font_->ink[id*font_->height+line];
                    for (unsigned col=0;col<font_->width;) {
                        if (!(bits&(1u<<col))) { ++col; continue; }
                        const auto from=col;
                        while (col<font_->width && (bits&(1u<<col))) ++col;
                        rect(x+float(from)*size,y+float(font_->height-line-1)*size,
                             float(col-from)*size,size,color,-.02f);
                    }
                }
                x+=advance;
                continue;
            }
            if (ch>='a' && ch<='z') ch-=32;
            if (ch>=0x430 && ch<=0x44f) ch-=32;
            if (ch==0x401 || ch==0x451) ch=0x415;
            if (ch>=0x410 && ch<=0x42f) ch=128+ch-0x410;
            else if (ch==0x20ac) ch=160;
            else if (ch>127) ch='?';
            glyph(static_cast<int>(ch),x,y,size,color); x+=6*size;
        }
    }

private:
    Scene& scene_;
    const BitmapFont* font_;
    std::uint32_t palette_ = 0;
};

void body(Painter& p) {
    // Original short-wheelbase box truck, local +X forward, +Y left, Z up.
    p.box(0,0,-.12f,4.76f,1.52f,.25f,rubber,steel,black);
    p.box(1.63f,0,.32f,1.74f,1.94f,.82f,orange,gold,ochre);
    p.box(1.48f,0,1.10f,1.38f,1.88f,.76f,petrol,glass,steel);
    p.box(1.49f,0,1.52f,1.50f,1.99f,.13f,orange,gold,ochre);
    p.block(.89f,0,1.10f,.13f,1.93f,.86f,gold);
    p.block(2.07f,0,1.10f,.09f,1.93f,.86f,orange);
    p.block(2.50f,0,.13f,.06f,1.22f,.30f,black);
    p.block(2.51f,0,-.16f,.12f,2.01f,.14f,steel);
    p.box(-.93f,0,.85f,3.30f,2.06f,1.69f,teal,cyan,petrol);
    p.block(-.93f,0,.04f,3.39f,2.14f,.10f,steel);
    p.box(-.93f,0,1.72f,3.40f,2.14f,.09f,alloy,alloy,steel);
    for (int j=-3;j<=3;++j) {
        p.box(-.93f,.26f*static_cast<float>(j),1.77f,3.18f,.18f,.024f,steel,pale,alloy);
    }
    for (float sign : {-1.f,1.f}) {
        p.block(2.10f,sign*1.07f,1.1f,.07f,.38f,.06f,black);
        p.box(2.10f,sign*1.24f,1.06f,.11f,.17f,.31f,black,steel,glass);
        p.block(2.51f,sign*.77f,.33f,.08f,.30f,.19f,lamp);
        p.block(1.08f,sign*.98f,.54f,.24f,.03f,.055f,black);
        p.block(1.58f,sign*.98f,.11f,1.20f,.06f,.10f,ochre);
        p.block(-.93f,sign*1.04f,.78f,3.29f,.04f,.13f,sun);
        p.block(-.93f,sign*1.04f,.62f,3.29f,.04f,.045f,white);
        for (float end : {-2.56f,.71f}) p.block(end,sign*1.03f,.88f,.07f,.07f,1.68f,alloy);
        p.box(-2.60f,sign*.514f,.87f,.04f,.99f,1.55f,petrol,alloy,teal);
        for (int j=0;j<7;++j)
            p.block(-2.627f,sign*.51f,.28f+.17f*static_cast<float>(j),.016f,.91f,.025f,cyan);
        p.block(-2.65f,sign*.51f,1.31f,.035f,.96f,.15f,sun);
        p.block(-2.65f,sign*.51f,1.18f,.035f,.96f,.05f,white);
        p.block(-2.68f,sign*.165f,.865f,.04f,.038f,1.40f,alloy);
        p.block(-2.71f,sign*.245f,.52f,.065f,.23f,.053f,black);
        for (float z : {.28f,.91f,1.51f}) p.block(-2.65f,sign*.94f,z,.09f,.17f,.08f,steel);
        p.block(-2.63f,sign*.86f,1.735f,.05f,.22f,.055f,lamp);
        p.block(-2.13f,sign*.86f,-.30f,.07f,.36f,.48f,black);
        for (int j=0;j<3;++j)
            p.block(-2.67f,sign*(.39f+.18f*static_cast<float>(j)),.20f,.02f,.13f,.043f,
                    j%2 ? white : orange);
        p.block(-2.57f,sign*.79f,-.11f,.08f,.40f,.19f,black);
        p.block(-2.63f,sign*.725f,-.11f,.04f,.21f,.135f,red);
        p.block(-2.63f,sign*.90f,-.11f,.04f,.10f,.135f,gold);
    }
    p.box(-2.53f,0,-.28f,.16f,2.08f,.11f,steel,alloy,steel);
    p.block(-2.61f,0,-.16f,.04f,.55f,.13f,pale);
    for (int i=0;i<6;++i) p.block(-2.637f,.18f-.065f*static_cast<float>(i),-.16f,.01f,.033f,.06f,petrol);
}

void tire(Painter& p, float r) {
    for (unsigned j=0;j<20;++j) {
        const float a=.314159265f*static_cast<float>(j), b=a+.314159265f;
        const auto radial = [](float angle,float y,float radius) -> Vec3 {
            return {radius*std::cos(angle),y,radius*std::sin(angle)};
        };
        p.face(radial(a,-.148f,r),radial(a,.148f,r),radial(b,.148f,r),radial(b,-.148f,r),
               j%2 ? rubber : black);
        for (float sign : {-1.f,1.f}) {
            const float m = sign<0 ? a : b, n = sign<0 ? b : a;
            const float u = sign*.148f;
            p.face(radial(m,u,r),radial(n,u,r),radial(n,u,r*.61f),radial(m,u,r*.61f),black);
            p.face(radial(m,u,r*.61f),radial(n,u,r*.61f),radial(n,u,r*.25f),radial(m,u,r*.25f),
                   j%4 ? alloy : steel);
            p.face(radial(m,u,r*.25f),radial(n,u,r*.25f),{0,u,0},{0,u,0},steel);
        }
    }
}

std::size_t plane(Scene& scene, Material material) {
    Mesh mesh;
    mesh.material = static_cast<std::uint32_t>(scene.materials.size());
    scene.materials.push_back(std::move(material));
    mesh.vertices = {{{-1,-1,0},{0,0}},{{1,-1,0},{1,0}},{{1,1,0},{1,1}},{{-1,1,0},{0,1}}};
    mesh.indices = {0,1,2,0,2,3};
    scene.meshes.push_back(std::move(mesh));
    return scene.meshes.size()-1;
}

// A visual horizon under the bridge, deliberately absent from the collision set.
void water(Scene& scene) {
    Material m;
    m.rgba.clear();
    m.width = m.height = 64;
    m.repeat = true;
    for (int j=0;j<64;++j) for (int i=0;i<64;++i) {
        const double a = .09817477*i, b = .09817477*j;
        const int light = static_cast<int>(5*std::sin(7*a-2*b)+4*std::cos(17*a+3*b)+2*std::sin(21*a-b));
        for (auto v : {55+light,135+light,158+light,255}) m.rgba.push_back(static_cast<std::uint8_t>(v));
    }
    Mesh surface;
    surface.material = static_cast<std::uint32_t>(scene.materials.size());
    scene.materials.push_back(std::move(m));
    for (int j=-16;j<=16;++j) for (int i=-16;i<=16;++i) {
        const float u = static_cast<float>(i), v = static_cast<float>(j);
        const auto start = surface.vertices.size();
        surface.vertices.push_back({{u*32,v*32,-scene.origin[2]},{u*2,v*2}});
        if (j<16 && i<16)
            for (unsigned index : {0u,1u,34u,0u,34u,33u})
                surface.indices.push_back(static_cast<std::uint16_t>(start+index));
    }
    scene.meshes.push_back(std::move(surface));
}

} // namespace

TruckRig append_truck(Scene& scene,float radius,bool open,PanelUnits units,TruckRoute route) {
    TruckRig rig{};
    rig.radius = radius;
    rig.speed=units.speed;
    Painter p(scene,route.font);
    // Only the historical bridge viewer needs its own sea plane at world Z=0.
    if (route.road) rig.route_metres=static_cast<float>(route.road->length())/1000.f;
    else water(scene);
    if (!open) for (const auto& gate : {west_gate,east_gate}) {
        p.mesh();
        const auto& a = gate[0];
        const auto& b = gate[1];
        for (int j=0;j<32;++j) {
            const double t = (j+.5)/32;
            const float x = static_cast<float>(a.x+t*(b.x-a.x))-scene.origin[0];
            const float y = static_cast<float>(a.y+t*(b.y-a.y))-scene.origin[1];
            const float z = static_cast<float>(a.z)-scene.origin[2];
            p.block(x,y,z+.85f,.28f,.80f,.37f,j%2 ? white : orange);
            if (j%3 == 0) p.block(x,y,z+.40f,.18f,.14f,.80f,steel);
        }
    }
    rig.body = p.mesh();
    body(p);
    rig.wheels = scene.meshes.size();
    for (int i=0;i<4;++i) { p.mesh(); tire(p,radius); }
    Material shadow;
    shadow.pass = Pass::transparent;
    shadow.width = shadow.height = 32;
    shadow.rgba.clear();
    for (int j=0;j<32;++j) for (int i=0;i<32;++i) {
        const auto edge = std::min({i,j,31-i,31-j});
        shadow.rgba.insert(shadow.rgba.end(),{7,18,24,static_cast<std::uint8_t>(std::min(165,edge*35))});
    }
    rig.shadow = plane(scene,std::move(shadow));
    Material sky;
    sky.width = 1;
    sky.height = 64;
    sky.rgba.clear();
    for (unsigned i=0;i<64;++i) {
        const auto t = std::min(32u,i>35 ? (i-35)*8/7 : 0u);
        sky.rgba.push_back(static_cast<std::uint8_t>(220-5*t));
        sky.rgba.push_back(static_cast<std::uint8_t>(232-3*t));
        sky.rgba.push_back(static_cast<std::uint8_t>(231-t));
        sky.rgba.push_back(255);
    }
    rig.sky = plane(scene,std::move(sky));
    rig.dash = p.mesh();
    p.rect(0,0,251,86,panel);
    p.rect(0,0,5,86,sun,-.01f);
    p.rect(17,11,166,4,steel,-.01f);
    p.rect(115,9,2,8,pale,-.02f);
    p.rect(193,0,58,86,petrol,-.01f);
    const auto label=units.speed==SpeedUnit::mph ? "MPH" : units.english ? "KM/H" : "КМ/Ч";
    p.text(label,134,27,2,pale,191);
    rig.digits = scene.meshes.size();
    for (int d=0;d<3;++d) for (int j=0;j<10;++j) {
        p.mesh();
        p.glyph(static_cast<char>('0'+j),18+38.f*static_cast<float>(d),26,6,white);
    }
    rig.gears = scene.meshes.size();
    for (unsigned j=0;j<VehicleSpec{}.ratios.size();++j) {
        p.mesh();
        if (route.road && j==2) p.glyph('D',210,25,5,sun);
        else if (j<11) p.glyph(j==0 ? 'R' : j==1 ? 'N' : static_cast<int>('0'+j-1),210,25,5,sun);
        else p.text(std::to_string(j-1),199,28,4,sun,250);
    }
    rig.region = scene.meshes.size();
    for (bool finish : {false,true}) {
        p.mesh();
        const auto place=route.road ? (finish ? route.road->to : route.road->from) : (finish ? "BF00" : "BE09");
        p.text(place,134,54,2,mint,191);
    }
    rig.progress = p.mesh();
    p.rect(15,9,6,8,sun,-.03f);
    rig.lamps = p.mesh();
    for (float side : {-1.f,1.f}) p.block(-2.66f,side*.725f,-.11f,.03f,.21f,.135f,brake);
    rig.running=p.mesh();
    for (float side : {-1.f,1.f}) {
        p.block(-2.659f,side*.73f,-.11f,.017f,.18f,.077f,red);
        p.block(2.56f,side*.77f,.33f,.027f,.30f,.19f,white);
        p.block(-2.67f,side*.86f,1.735f,.02f,.22f,.055f,sun);
    }
    rig.reverse=p.mesh();
    for (float side : {-1.f,1.f}) p.block(-2.66f,side*.90f,-.11f,.03f,.10f,.135f,white);
    rig.park=p.mesh();
    p.glyph('B',149,54,2,brake);
    const auto banner=[&](const std::string& label) {
        const auto id=p.mesh();
        p.rect(-147,-26,294,52,panel);
        p.rect(-147,-26,5,52,sun,-.01f);
        float x=-float(label.size())*6;
        for (auto c:label) { p.glyph(c,x,-7,2,white); x+=12; }
        return id;
    };
    rig.pause=banner("PAUSE   P");
    rig.restart=banner("RESTART   ENTER / ESC");
    return rig;
}

void install_vehicle(Scene& scene,TruckRig& rig,VisualModel outside,VisualModel inside) {
    // TECH/B3D use local right/forward/up. The driving frame uses
    // forward/left/up. Anchor the model above the road at its axle line.
    using V=VisualModel;
    const auto mid=.5f*(outside.low[1]+outside.high[1]);
    rig.width=outside.high[0]-outside.low[0];
    rig.height=outside.high[2]-outside.low[2];
    rig.rear=outside.low[1]-mid;
    rig.front=outside.high[1]-mid;
    float hub=outside.low[2]+rig.radius;
    for (unsigned i=0;i<V::body;++i)
        if (outside.mounted[i]) { hub=outside.hubs[i][2]; break; }
    auto attach=[&](VisualModel& visual,bool cab) {
        auto& batch=cab ? rig.inside : rig.outside;
        const auto first=static_cast<unsigned>(scene.materials.size());
        for (auto& m:visual.scene.materials) scene.materials.push_back(std::move(m));
        auto convert=[&](const Vec3& p) -> Vec3 {
            if (cab) return {p[1],-p[0],p[2]};
            return {p[1]-mid,-p[0],p[2]-hub-float(ride)};
        };
        for (std::size_t i=0;i<visual.scene.meshes.size();++i) {
            auto& m=visual.scene.meshes[i];
            m.material+=first;
            for (auto& vertex:m.vertices) vertex.position=convert(vertex.position);
            m.center=convert(m.center);
            const auto part=visual.attachment.at(i);
            batch.push_back({scene.meshes.size(),part,convert(visual.hubs.at(part)),visual.states.at(i)});
            scene.meshes.push_back(std::move(m));
        }
    };
    attach(outside,false);
    attach(inside,true);
}

Camera chase_camera(const TruckRig& rig,const TripState& s,bool bonnet,Viewpoint view) {
    const auto& a=view.sight;
    const bool loaded=!rig.outside.empty() && !rig.inside.empty();
    const float chase=loaded ? std::max(8.65f,5.5f-rig.rear+rig.height*.36f) : 8.65f;
    const float radius=bonnet ? (loaded ? -std::max(.5f,rig.front-1.6f) : -2.35f) : chase*float(a.zoom);
    const float offset=bonnet ? 0.f : (loaded ? chase*.341f : 2.95f)*float(a.zoom);
    const float angle=float(s.yaw+(bonnet ? 0 : a.orbit+a.glance));
    const auto c=std::cos(angle),sn=std::sin(angle);
    const float look=bonnet ? 12.f : 6.f;
    float dx=-c*radius-sn*offset,dy=-sn*radius+c*offset;
    float dz=bonnet ? (loaded ? rig.height*.48f : 1.53f) : (loaded ? 1.55f+rig.height*.6f : 2.73f)+float(a.height);
    // Keep the eye on this side of nearby road barriers. Ignore a wall on
    // another floor, even when its horizontal projection crosses the boom.
    if (!bonnet && view.road) {
        double nearest=1;
        for (const auto& cell:view.road->cells) for (const auto& wall:cell.walls) {
            const double x=wall[0].x-s.x,y=wall[0].y-s.y;
            const double u=wall[1].x-wall[0].x,v=wall[1].y-wall[0].y;
            const double det=dx*v-dy*u;
            if (std::abs(det)<1e-8) continue;
            const double t=(x*v-y*u)/det,j=(x*dy-y*dx)/det;
            if (t<=0 || t>=nearest || j<0 || j>1) continue;
            const double floor=wall[0].z+j*(wall[1].z-wall[0].z);
            if (s.z+dz*t>=floor-.5 && s.z+dz*t<=floor+5.) nearest=t;
        }
        if (nearest<1) {
            const float shortened=std::max(.10f,float(nearest)-.35f/std::hypot(dx,dy));
            dx*=shortened; dy*=shortened;
            dz=std::max(dz*shortened,loaded ? rig.height+.4f : 2.4f);
        }
        // On a steep shore the full chase boom can run through the ground
        // behind the cab. Sample the physical surface, independent of LOD.
        if (!view.road->cells.empty()) if (const auto& terrain=view.road->cells.front().terrain) {
            for (int i=1;i<=16;++i) {
                const double t=double(i)/16;
                if (auto h=terrain->height(s.x+dx*t,s.y+dy*t))
                    dz=std::max(dz,float((*h+std::max(.45,t*1.6)-s.z)/t));
            }
        }
    }
    const auto heading=angle+(bonnet ? float(a.glance) : 0.f);
    const float x=float(s.x),y=float(s.y),z=float(s.z);
    const auto target=bonnet && a.glance ? Vec3{x+dx+look*std::cos(heading),y+dy+look*std::sin(heading),
                                                 z+dz-.6f+float(s.pitch)*look} :
        Vec3{x+look*std::cos(heading),y+look*std::sin(heading),z+(bonnet ? (loaded ? -.48f : .48f) : .07f)+float(s.pitch)*look};
    return {{x+dx,y+dy,z+dz},target,bonnet && loaded ? 68.f : 54.f};
}

TruckFrame follow(const Scene& scene, const TruckRig& rig, const TripState& previous,
                  const TripState& state, double alpha, float aspect, bool bonnet,const WeatherFrame* weather,Viewpoint view) {
    const auto mix = [alpha](double a,double b) { return static_cast<float>(a+(b-a)*alpha); };
    const auto tip=mix(previous.tip.angle,state.tip.angle);
    const float vertical=std::max(0.f,rig.height-2.f*(rig.radius+float(ride)));
    const float lift=std::abs(std::sin(tip))*std::max(0.f,rig.width*.5f-rig.radius-float(ride))+
                     std::max(0.f,-std::cos(tip))*vertical;
    const float x = mix(previous.x,state.x), y = mix(previous.y,state.y), z = mix(previous.z,state.z)+lift;
    const float yaw = mix(previous.yaw,state.yaw), pitch = mix(previous.pitch,state.pitch);
    const float roll = mix(previous.roll,state.roll)+tip;
    const float c = std::cos(yaw), s = std::sin(yaw);
    const bool loaded=!rig.outside.empty() && !rig.inside.empty();
    TripState interpolated{};
    interpolated.x=x; interpolated.y=y; interpolated.z=z;
    interpolated.yaw=yaw; interpolated.pitch=pitch;
    const auto camera=chase_camera(rig,interpolated,bonnet,view);
    TruckFrame result;
    result.frame = project(scene,camera,aspect).value();
    result.frame.sky = {.86f,.91f,.91f,1};
    result.frame.fog_start = 75;
    result.frame.fog_end = 210;
    if (weather) illuminate(result.frame,*weather,bonnet);
    if (weather && weather->lights!=Beam::off) {
        const auto front=loaded ? rig.front : 2.4f;
        result.frame.headlights={x-scene.origin[0]+front*c,y-scene.origin[1]+front*s,
            z-scene.origin[2]-rig.radius-float(ride)+.9f+front*std::sin(pitch),
            loaded ? std::clamp(rig.width*.37f,.4f,1.3f) : .8f};
        result.frame.forward={c,s,std::sin(pitch),0};
    }
    auto& matrices = result.transforms;
    const auto& clip = result.frame.clip;
    matrices.assign(scene.meshes.size(),clip);
    const auto local = pose(x-scene.origin[0],y-scene.origin[1],z-scene.origin[2],yaw,pitch,roll);
    const auto body_clip = chain(clip,local);
    matrices.at(rig.body) = matrices.at(rig.lamps) = body_clip;
    matrices.at(rig.running)=matrices.at(rig.reverse)=body_clip;
    const float spin = -mix(previous.drive.position_m,state.drive.position_m)/rig.radius;
    for (unsigned i=0;i<4;++i) {
        const float u = static_cast<float>(wheel_x(i)), v = static_cast<float>(wheel_y(i));
        const auto h = mix(previous.wheels[i].height,state.wheels[i].height);
        matrices.at(rig.wheels+i) = chain(clip,pose(x+u*c-v*s-scene.origin[0],y+u*s+v*c-scene.origin[1],
            h+rig.radius-scene.origin[2],yaw+(i<2 ? static_cast<float>(state.steering) : 0.f),spin));
    }
    if (loaded) {
        using V=VisualModel;
        const auto around=[](const Vec3& p,float steer,float rotation,float tilt,float travel) {
            const auto pivot=pose(p[0],p[1],p[2]+travel,steer,rotation,tilt);
            return chain(pivot,pose(-p[0],-p[1],-p[2]));
        };
        for (const auto& b:rig.outside) {
            auto matrix=body_clip;
            if (b.part<V::body) {
                const auto k=b.part<2 ? b.part : 2+b.part%2;
                const auto h=mix(previous.wheels[k].height,state.wheels[k].height);
                const auto drift=std::clamp(h+rig.radius-z-b.pivot[2],-.3f,.3f);
                const auto steer=k<2 ? mix(previous.steering,state.steering) : 0.f;
                matrix=chain(body_clip,around(b.pivot,steer,spin,0,drift));
            }
            matrices.at(b.mesh)=matrix;
        }
        const auto cockpit=chain(clip,pose(camera.eye[0]-scene.origin[0],camera.eye[1]-scene.origin[1],
                                         camera.eye[2]-scene.origin[2],yaw,pitch,roll));
        for (const auto& b:rig.inside) {
            auto matrix=cockpit;
            float rotation=0;
            if (b.part==V::steering) rotation=-3.3f*float(state.steering);
            else if (b.part==V::speed) rotation=-4.2f*std::min(1.f,float(std::abs(state.drive.speed_m_s)*3.6/160));
            else if (b.part==V::tachometer) rotation=-4.2f*std::min(1.f,float(state.drive.rpm/5500));
            else if (b.part>=V::blade && weather) {
                result.frame.model_wiper=true;
                rotation=-1.85f*float(weather->wiper);
            }
            if (rotation) matrix=chain(cockpit,around(b.pivot,0,0,rotation,0));
            matrices.at(b.mesh)=matrix;
        }
    }
    float ground=0;
    for (unsigned i=0;i<4;++i)
        ground+=mix(previous.wheels[i].height,state.wheels[i].height)*.25f;
    auto shadow = pose(0,0,ground-z+.035f);
    shadow[0] = loaded ? rig.front+.4f : 3.2f;
    shadow[5] = loaded ? rig.width*.58f : 1.42f;
    matrices.at(rig.shadow) = chain(body_clip,shadow);
    matrices.at(rig.sky) = pose(0,0,.99997f);
    auto panel = pose(-1.f+48.f/(720*aspect),-1.f+48.f/720,-.85f);
    panel[0] = 2.f/(720*aspect);
    panel[5] = 2.f/720;
    for (auto i=rig.dash; i<rig.lamps; ++i) matrices.at(i) = panel;
    matrices.at(rig.park)=panel;
    auto modal=pose(0,0,-.96f);
    modal[0]=panel[0]; modal[5]=panel[5];
    matrices.at(rig.pause)=matrices.at(rig.restart)=modal;
    const bool guided = rig.route_metres>0;
    const auto distance = mix(previous.drive.position_m,state.drive.position_m);
    const auto progress = std::clamp(guided ? distance/rig.route_metres : (x+380)/300,0.f,1.f);
    const auto region = guided ? unsigned(progress>=.5f) : state.region;
    // The route follower has no manual gear selection. Indicate motion without inventing a gear ratio.
    const auto gear = guided ? (state.drive.speed_m_s>0 ? 2u : 1u) : state.drive.gear;
    matrices.at(rig.progress) = chain(panel,pose(164*progress,0,0));
    const auto reading=std::min(999u,speed_reading(state.drive.speed_m_s,rig.speed));
    using Visual=model::VisualModel;
    const auto lamps=(state.braking ? Visual::brake : 0u) |
        (state.drive.gear==0 ? Visual::reverse : 0u) |
        (weather && weather->lights!=Beam::off ? Visual::running : 0u);
    auto& commands = result.frame.commands;
    const auto& active=bonnet ? rig.inside : rig.outside;
    commands.erase(std::remove_if(commands.begin(),commands.end(),[&](const Command& cmd) {
        const auto i = cmd.mesh;
        if (i==rig.park) return !view.parked;
        if (i==rig.pause) return !view.paused || view.confirm;
        if (i==rig.restart) return !view.confirm;
        if (i == rig.sky) return weather!=nullptr;
        if (loaded && i>=rig.outside.front().mesh) {
            const bool cab=i>=rig.inside.front().mesh;
            if (cab!=bonnet) return true;
            return !(active.at(i-active.front().mesh).states&(1u<<lamps));
        }
        if (loaded && (i==rig.running || i==rig.lamps || i==rig.reverse || (i>=rig.body && i<rig.shadow))) return true;
        if (i == rig.running) return bonnet || !weather || weather->lights==Beam::off;
        if (i == rig.reverse) return bonnet || state.drive.gear!=0;
        if (i == rig.lamps) return bonnet || !state.braking;
        if (i == rig.shadow) return bonnet || state.contacts != 4;
        if (i >= rig.body && i < rig.shadow) return bonnet;
        if (i >= rig.digits && i < rig.gears) {
            const auto group = (i-rig.digits)/10;
            const auto divisor = group==0 ? 100u : group==1 ? 10u : 1u;
            return (divisor > 1 && reading < divisor) || (i-rig.digits)%10 != reading/divisor%10;
        }
        if (i >= rig.gears && i < rig.region) return i != rig.gears+gear;
        if (state.free_drive && i>=rig.region && i<=rig.progress) return true;
        if (i >= rig.region && i < rig.progress) return i != rig.region+region;
        return false;
    }),commands.end());
    for (auto& command:commands) {
        const auto i=command.mesh;
        if (loaded && i>=active.front().mesh)
            command.unlit=active.at(i-active.front().mesh).states!=Visual::always;
        else if ((weather && i>=rig.dash && i<=rig.reverse) || (i>=rig.park && i<=rig.restart)) command.unlit=true;
    }
    return result;
}

TruckFrame menu_frame(Scene& scene,const MenuView& view,float aspect,const BitmapFont* font) {
    scene={};
    Painter p(scene,font);
    p.mesh();
    using M=MenuView;
    p.rect(0,0,M::width,M::height,ink);
    p.rect(0,0,312,M::height,panel,-.001f);
    p.rect(0,456,M::width,84,petrol,-.002f);
    p.rect(40,455,258,4,sun,-.003f);
    p.text("REHT2",46,483,5,white,300);
    p.text(view.splash ? (font && !font->cyrillic ? "TIME TO DRIVE" : "ПОРА В ДОРОГУ") : view.heading,342,488,3,mint,912);
    const auto y=[](unsigned i) {return float(M::height-M::first-M::row_height+4)-float(i*M::row_height);};
    if (view.splash) {
        p.text("01",54,224,14,sun,300);
        p.text(font && !font->cyrillic ? "LONG HAUL" : "ДАЛЬНИЕ РЕЙСЫ",342,267,5,white,920);
        p.text(font && !font->cyrillic ? "WORLD AND CONTROLS READY" : "УПРАВЛЕНИЕ И МИР ЗАГРУЖЕНЫ",342,213,2,mint,920);
        p.text(font && !font->cyrillic ? "ENTER   SKIP" : "ENTER   ПРОПУСТИТЬ",342,78,2,white,920);
    } else {
        for (unsigned i=0;i<view.nav.size() && i<M::visible;++i) {
            const bool active=i==view.section;
            if (active) {
                p.rect(M::nav_left,y(i),M::nav_right-M::nav_left,34,teal,-.005f);
                p.rect(M::nav_left,y(i),4,34,view.inside ? mint : sun,-.01f);
            }
            p.text(view.nav[i].name,M::nav_left+16,y(i)+10,2,
                   !view.nav[i].enabled ? steel : active && !view.inside ? sun : white,298);
        }
        for (unsigned i=0;i<M::visible && i+view.offset<view.rows.size();++i) {
            const auto& row=view.rows[i+view.offset];
            const bool active=view.inside && view.cursor==i+view.offset;
            p.rect(M::left,y(i),M::right-M::left,34,active ? teal : panel,-.005f);
            if (active) p.rect(M::left,y(i),5,34,view.capture ? brake : sun,-.01f);
            p.text(row.name,M::left+16,y(i)+10,2,!row.enabled ? steel : active ? sun : white,
                   row.value.empty() ? 910.f : 605.f);
            p.text(row.value,608,y(i)+10,2,row.enabled ? mint : steel,view.section==0 ? 795.f : 914.f);
            if (row.enabled && (view.adjust || (view.section==0 && i) || (view.section==3 && !view.capture))) {
                p.text("-",821,y(i)+10,2,white,854);
                p.text("+",879,y(i)+10,2,white,916);
            }
        }
        if (view.rows.size()>M::visible) {
            const float size=338.f/static_cast<float>(view.rows.size());
            p.rect(928,422-size*float(view.offset+M::visible),4,size*M::visible,mint,-.005f);
        }
        p.text(view.foot,46,99,2,view.recording ? brake : mint,304);
        p.rect(0,0,M::width,60,petrol,-.003f);
        p.text(view.hint,46,23,2,view.capture ? sun : white,930);
    }
    TruckFrame result;
    result.frame.sky={.024f,.067f,.09f,1};
    const auto scale=std::min(2.f/M::height,2.f*aspect/M::width);
    auto m=pose(-480*scale/aspect,-270*scale,0);
    m[0]=scale/aspect; m[5]=scale;
    result.transforms.push_back(m);
    result.frame.commands.push_back({0,0,Pass::opaque,0,true});
    return result;
}

std::size_t append_card(Scene& scene,const TruckCard& card) {
    Painter p(scene);
    const auto mesh=p.mesh();
    p.rect(0,0,584,472,panel);
    p.rect(0,415,584,57,petrol,-.01f);
    p.rect(0,0,6,472,sun,-.01f);
    p.text(card.title,25,433,3,mint,562);
    for (unsigned i=0;i<card.rows.size();++i) {
        const auto& field=card.rows[i];
        const float y=391-28.f*float(i);
        if (i==6 || i==12) p.rect(7,y-7,577,28,petrol,-.01f);
        p.text(field.label,25,y,2,i==6 ? mint : pale,221);
        p.text(field.value,241,y,2,i==12 ? sun : white,561);
        if (field.fill) {
            p.rect(241,y-6,304,3,steel,-.01f);
            if (*field.fill) p.rect(241,y-6,4.f*float(std::min(*field.fill,76u)),3,mint,-.02f);
        }
    }
    p.text(card.footer,25,17,2,sun,562);
    return mesh;
}

std::size_t append_page(Scene& scene,const std::vector<std::string>& lines) {
    Painter p(scene);
    const auto mesh=p.mesh();
    p.rect(0,0,584,472,panel);
    p.rect(0,412,584,60,petrol,-.01f);
    p.rect(0,0,6,472,sun,-.01f);
    const auto line=[&](const std::string& str,float y,float size,Paint color) {
        p.text(str,26,y,size,color,564);
    };
    for (std::size_t i=0;i<lines.size() && i<12;++i)
        line(lines[i],i ? 416-31*float(i) : 432,i ? 2.f : 3.f,i ? i%2 ? white : pale : mint);
    line("ESC / RETURN TO ROAD",20,2,sun);
    return mesh;
}
void show_page(TruckFrame& f,std::size_t mesh,float aspect) {
    const auto scale=std::min(2.f/720,1.9f*aspect/584);
    auto m=pose(-292*scale/aspect,-236*scale,-.95f);
    m[0]=scale/aspect; m[5]=scale;
    f.transforms.at(mesh)=m;
    for (auto& command:f.frame.commands) if (command.mesh==mesh) command.unlit=true;
}

std::size_t append_rec(Scene& scene) {
    Painter p(scene);
    const auto mesh=p.mesh();
    p.rect(0,0,84,28,ink);
    p.rect(9,8,12,12,brake,-.01f);
    p.text("REC",32,7,2,white,80);
    return mesh;
}
void show_rec(TruckFrame& f,std::size_t mesh,float aspect) {
    const auto scale=std::min(2.f/540,2.f*aspect/960);
    auto m=pose(1.f-100*scale/aspect,1.f-44*scale,-.95f);
    m[0]=scale/aspect; m[5]=scale;
    f.transforms.at(mesh)=m;
    for (auto& command:f.frame.commands) if (command.mesh==mesh) command.unlit=true;
}
VideoPanel append_transport(Scene& scene) {
    Painter p(scene);
    VideoPanel b;
    b.base=p.mesh();
    p.rect(211,10,538,80,ink);
    constexpr const char* keys[]={"HOME","PREV","-","REV","STOP","PLAY","+","NEXT","EXIT"};
    for (unsigned i=0;i<9;++i) {
        const float x=219+58*float(i);
        p.rect(x,18,56,36,i==8 ? petrol : panel,-.01f);
        p.text(keys[i],x+28-6*float(std::char_traits<char>::length(keys[i])),29,2,i==8 ? sun : white,x+56);
    }
    p.rect(220,69,292,4,steel,-.01f);
    p.text("X",572,64,2,mint,634);
    p.text("/",660,64,2,steel,715);
    b.cursor=p.mesh();
    p.rect(217,63,6,16,sun,-.02f);
    p.mesh(); p.text("-",519,64,2,mint,579);
    p.mesh(); p.rect(546,64,2,2,mint,-.02f);
    b.digits=scene.meshes.size();
    for (unsigned i=0;i<14;++i) for (unsigned n=0;n<10;++n) {
        p.mesh();
        const float x=i<2 ? 530.f+21*float(i) : (i<8 ? 590.f+11*float(i-2) : 673.f+11*float(i-8));
        p.glyph(int('0'+n),x,64,2,i<2 ? mint : white);
    }
    b.end=scene.meshes.size();
    return b;
}
void show_transport(TruckFrame& f,const VideoPanel& b,unsigned tick,unsigned total,int rate,float aspect) {
    const auto scale=std::min(2.f/540,2.f*aspect/960);
    auto m=pose(-480*scale/aspect,-270*scale,-.96f);
    m[0]=scale/aspect; m[5]=scale;
    std::array<unsigned,14> digits{};
    auto put=[&](unsigned at,unsigned n,unsigned value){
        while (n) { digits[at+--n]=value%10; value/=10; }
    };
    put(0,2,unsigned(std::abs(rate)));
    put(2,6,tick); put(8,6,total);
    auto& commands=f.frame.commands;
    commands.erase(std::remove_if(commands.begin(),commands.end(),[&](Command& cmd){
        const auto i=cmd.mesh;
        if (i<b.base || i>=b.end) return false;
        cmd.unlit=true;
        f.transforms.at(i)=i==b.cursor ? chain(m,pose(292.f*float(tick)/float(std::max(total,1u)),0,0)) : m;
        if (i==b.cursor+1) return rate>=0;
        return i>=b.digits && digits[(i-b.digits)/10]!=(i-b.digits)%10;
    }),commands.end());
}

// A heading-up display. Road samples use the selected WAY branch, while
// the next mandatory plane remains visible even after missing a turn.
SportRadar sport_radar(const Arena& field,const SportFrame& f,unsigned mine) {
    SportRadar chart;
    if (mine>=seats || !f.cars[mine].id || field.sport!=f.options.sport) return chart;
    const auto& c=f.cars[mine];
    const bool ball=field.sport==Sport::ball;
    const auto x=ball ? field.centre[0] : c.pose.x,y=ball ? field.centre[1] : c.pose.y;
    const auto cs=std::cos(c.pose.yaw),sn=std::sin(c.pose.yaw);
    const auto scale=ball ? 1.22 : .39;
    const auto pin=[&](double px,double py,bool clamp) {
        const auto dx=px-x,dy=py-y;
        const auto r=std::hypot(dx,dy)*scale;
        if (!clamp && r>71) return SportPin{};
        const auto k=r>71 ? 71*scale/r : scale;
        return SportPin{float((sn*dx-cs*dy)*k),float((cs*dx+sn*dy)*k),true};
    };
    for (unsigned i=0;i<seats;++i) {
        const auto& e=f.cars[i];
        if (e.active() || (i==mine && !e.out)) chart.cars[i]=pin(e.pose.x,e.pose.y,ball);
    }
    if (ball) {
        chart.target=pin(f.ball.x,f.ball.y,true);
        return chart;
    }
    if (!c.active()) return chart;
    const bool trial=field.sport==Sport::trial;
    if (trial && c.progress<field.boxes.size()) {
        const auto& g=field.boxes[c.progress];
        chart.target=pin((g.west+g.east)*.5,(g.south+g.north)*.5,true);
    } else if (!trial && c.progress<field.track.gates.size()) {
        const auto& g=field.track.gates[c.progress].centre;
        chart.target=pin(g[0],g[1],true);
    }
    const auto& road=trial ? field.routes[mine].road : field.track.lap;
    if (road.marks.size()<2 || !road.length()) return chart;
    for (unsigned i=0;i<chart.trail.size();++i) {
        auto at=c.station+8000u*(i+1);
        if (!trial) at%=road.length();
        if (at>road.length()) break;
        const auto next=std::lower_bound(road.marks.begin()+1,road.marks.end(),at,
                                        [](const RoadMark& a,unsigned s){return a.mm<s;});
        const auto& prev=*(next-1);
        if (next->mm<=prev.mm || at<prev.mm) continue;
        const auto u=double(at-prev.mm)/(next->mm-prev.mm);
        chart.trail[i]=pin(prev.xyz[0]+u*(next->xyz[0]-prev.xyz[0]),
                           prev.xyz[1]+u*(next->xyz[1]-prev.xyz[1]),i==0);
    }
    return chart;
}

SportPanel append_sport(Scene& scene,const Arena& arena,const SportFrame& f,unsigned mine) {
    Painter p(scene);
    SportPanel b;
    b.base=p.mesh();
    p.rect(16,484,404,40,ink);
    p.rect(16,484,5,40,sun,-.01f);
    const auto sport=f.options.sport;
    p.text(sport==Sport::ball ? "ТРАКБОЛ" : sport==Sport::trial ? "ТРИАЛ" : "КОЛЬЦО",32,497,2,white,138);
    p.text(sport==Sport::ball ? "/ 1000" : "/ 03",215,497,2,pale,310);
    p.rect(307,490,2,28,petrol,-.01f);
    p.text(":",363,497,2,mint,386);
    b.status=scene.meshes.size();
    for (auto line:{"ENTER  СТАРТ","ЖДЁМ ИГРОКОВ","НА СТАРТ","ТРИ","ДВА","ОДИН","МАРШ",
                    "ОБРАТНЫЙ ХОД","ПРОПУСК","КОНТРОЛЬ","КРУГ","ФИНИШ","УДАР","ЗА ГРАНИЦЕЙ","ВОЗВРАТ",
                    "СХОД","МЯЧ","ШТАНГА","ГОЛ","ПОБЕДА","ИТОГИ","НИЧЬЯ"}) {
        p.mesh();
        p.rect(372,410,216,42,ink);
        p.rect(372,410,216,3,mint,-.01f);
        unsigned len=0;
        for (auto ch:std::string_view(line)) if ((ch&192)!=128) ++len;
        p.text(line,480-6*float(len),425,2,white,580);
    }
    b.table=p.mesh();
    p.rect(680,480-26*float(f.count()),264,44+26*float(f.count()),ink);
    p.rect(680,520,264,4,mint,-.01f);
    for (unsigned i=0;i<seats;++i) {
        const auto& c=f.cars[i];
        if (!c.id) continue;
        p.text(c.player.name,695,470-float(i)*26,2,i==mine ? sun : white,870);
    }
    p.mesh(); p.text("ИГРОК         ГОТОВ",694,495,2,white,940);
    p.mesh(); p.text(sport==Sport::ball ? "ИГРОК          ОЧКИ":"ИГРОК         МЕСТО",694,495,2,white,940);
    b.digits=scene.meshes.size();
    for (unsigned pos=0;pos<40;++pos) for (unsigned n=0;n<10;++n) {
        p.mesh();
        float x=0,y=497;
        if (pos<4) x=156+float(pos)*12;
        else if (pos<8) x=336+float(pos-4)*12+(pos>=6 ? 14.f : 0.f);
        else { x=882+float(pos%4)*12; y=470-float((pos-8)/4)*26; }
        p.glyph(int('0'+n),x,y,2,pos<4 ? sun : mint);
    }
    b.map=p.mesh();
    p.rect(778,16,166,166,ink);
    p.rect(778,16,166,3,mint,-.01f);
    p.rect(858,173,6,3,sun,-.01f);
    p.rect(858,23,6,2,cyan,-.01f);
    p.rect(782,96,2,6,cyan,-.01f);
    p.rect(938,96,2,6,cyan,-.01f);
    b.field=p.mesh();
    if (sport==Sport::ball) {
        p.rect(-36,-.5f,72,1,teal);
        p.rect(-3,-.5f,6,1,white,-.01f);
        p.rect(-.5f,-3,1,6,white,-.01f);
        const auto& origin=arena.centre;
        for (const auto& r:arena.rink) {
            const auto& a=r.edge.a;
            const auto& q=r.edge.b;
            const float x=float((a[0]-origin[0])*1.22),y=float((a[1]-origin[1])*1.22);
            const float u=float((q[0]-origin[0])*1.22),v=float((q[1]-origin[1])*1.22);
            const auto k=(r.award ? 1.6f : .8f)/std::max(.01f,std::hypot(u-x,v-y));
            const auto dx=(y-v)*k,dy=(u-x)*k;
            p.face({x-dx,y-dy,0},{u-dx,v-dy,0},{u+dx,v+dy,0},{x+dx,y+dy,0},r.award ? mint : cyan);
        }
    } else {
        for (int i=-1;i<=1;i+=2) {
            p.rect(float(i)*30,-.5f,1,1,cyan);
            p.rect(0,float(i)*30,1,1,cyan);
        }
    }
    b.trail=scene.meshes.size();
    for (unsigned j=0;j<SportRadar::samples;++j) {
        p.mesh(); p.rect(-1.5f,-1.5f,3,3,mint);
    }
    b.pins=scene.meshes.size();
    for (unsigned j=0;j<seats;++j) {
        p.mesh();
        if (j==mine) {
            p.face({-5,-5,0},{0,-3,0},{5,-5,0},{0,8,0},sun);
        } else p.rect(-2.5f,-2.5f,5,5,brake);
    }
    b.target=p.mesh();
    if (sport==Sport::ball) {
        p.rect(-4,-2,8,4,white);
        p.rect(-2,-4,4,8,white);
    } else {
        p.rect(-5,-5,10,2,white);
        p.rect(-5,3,10,2,white);
        p.rect(-5,-3,2,6,white);
        p.rect(3,-3,2,6,white);
    }
    b.end=scene.meshes.size();
    return b;
}

void show_sport(TruckFrame& f,const SportPanel& b,const Arena& arena,const SportFrame& s,unsigned me,bool roster,float aspect) {
    const auto radar=sport_radar(arena,s,me);
    const auto& c=s.cars[me];
    const auto scale=std::min(2.f/540,2.f*aspect/960);
    auto m=pose(-480*scale/aspect,-270*scale,-.93f);
    m[0]=scale/aspect; m[5]=scale;
    unsigned status=99;
    if (s.stage==Stage::loading) status=me || std::any_of(s.cars.begin(),s.cars.end(),[](auto& car){
        return car.id && !car.ready;
    }) ? 1u : 0u;
    if (s.stage==Stage::countdown) status=2+std::min(3u,(s.tick+hz/2)/hz);
    if (s.stage==Stage::playing && s.elapsed<hz) status=6;
    if (s.stage==Stage::playing && c.notice) status=6+unsigned(c.event);
    if (s.stage==Stage::results) status=!s.winner ? 21 : s.winner==c.id ? 19 : 20;
    roster|=s.stage!=Stage::playing;
    std::array<unsigned,40> digits{};
    digits.fill(10);
    auto write=[&](unsigned pos,unsigned n,unsigned value){
        while (n) { digits[pos+--n]=value%10; value/=10; }
    };
    bool ball=s.options.sport==Sport::ball;
    if (ball) write(0,4,c.score);
    else write(2,2,s.options.sport==Sport::trial ? c.progress : std::min(3u,c.laps+1));
    const auto seconds=((c.finish ? c.finish : s.elapsed)+c.penalty)/hz;
    write(4,2,seconds/60); write(6,2,seconds%60);
    for (unsigned i=0;i<seats;++i) if (roster && s.cars[i].id) {
        const auto& e=s.cars[i];
        if (s.stage==Stage::loading) write(11+i*4,1,e.ready);
        else if (!e.out && ball) write(8+i*4,4,e.score);
        else if (!e.out) write(11+i*4,1,e.rank);
    }
    auto& commands=f.frame.commands;
    commands.erase(std::remove_if(commands.begin(),commands.end(),[&](Command& cmd){
        const auto i=cmd.mesh;
        if (i<b.base || i>=b.end) return false;
        cmd.unlit=true;
        f.transforms.at(i)=m;
        if (i>=b.map) {
            if (s.stage==Stage::results || s.stage==Stage::closed) return true;
            if (i==b.map) return false;
            if (i==b.field) {
                f.transforms.at(i)=chain(m,pose(861,99,-.005f,1.57079633f-float(c.pose.yaw)));
                return false;
            }
            const auto& dot=i==b.target ? radar.target : i>=b.pins ? radar.cars[i-b.pins] : radar.trail[i-b.trail];
            if (!dot.visible) return true;
            f.transforms.at(i)=chain(m,pose(861+dot.x,99+dot.y,i<b.pins ? -.02f : i==b.pins+me ? -.05f : -.035f));
            return false;
        }
        if (i>=b.digits) return digits[(i-b.digits)/10]!=(i-b.digits)%10;
        if (i==b.table+1) return !roster || s.stage!=Stage::loading;
        if (i==b.table+2) return !roster || s.stage==Stage::loading;
        if (i==b.table) return !roster;
        return i>=b.status && i-b.status!=status;
    }),commands.end());
}

RoadPanel append_road_panel(Scene& scene,bool euro) {
    Painter p(scene);
    RoadPanel b;
    const auto text=[&](const std::string& line,float x,float y,Paint color) {
        for (char c:line) { p.glyph(c,x,y,2,color); x+=12; }
    };
    b.base=p.mesh();
    p.rect(0,104,292,32,petrol);
    p.rect(0,104,5,32,sun,-.01f);
    p.text(euro ? "CASH   €" : "CASH   $",17,113,2,pale,150);
    p.mesh(); text("-",159,113,brake);
    p.mesh(); p.rect(0,0,292,104,panel); p.rect(0,0,5,104,cyan,-.01f);
    p.mesh(); text("-",159,36,brake);
    p.mesh(); p.text(euro ? "COST   €" : "COST   $",17,36,2,pale,150);
    p.mesh(); p.text(euro ? "PAY    €" : "PAY    $",17,36,2,pale,150);
    b.title=scene.meshes.size();
    for (auto line:{"CB / SCAN","CB / CALL","CB / DEALER","F8 / FUEL","F8 / SERVICE",
                    "FUEL","OPTION","PUMPING","RECEIPT","F12 / SOS","PAID / ENTER","GPS / 100 M","GPS / OFF ROAD",
                    "EMPTY","I / WAREHOUSE","Y / FOR SALE","Y / HIRE","BANKRUPT",
                    "CB / DEMAND","UNDER FIRE","AIR PATROL","LOAD SEIZED","BURNT","ROBBED","STOP NOW","OVERTURNED",
                    "CARGO FOUND","COUPLED","LOADED TRAILER","EMPTY TRAILER","UNCOUPLED","NO ENTRY","AIR ATTACK","SUBMERGED",
                    "NEW SHORTCUT","ORDER EXPIRED","ORDER CANCELLED"}) {
        p.mesh(); text(line,17,81,mint);
    }
    b.hint=scene.meshes.size();
    for (auto line:{"F6 CALL    F7 BACK","0 HELP   F11 CONFIRM","F9 FULL   F10 PAY",
                    "F9 FIX    F10 PAY","F7 CANCEL","F5 CB    F12 SOS","F11 CONFIRM  F7 BACK",
                    "1 MOVE   2 DUMP","3 WAIVE   4 ESCORT","7 TRUCE   8 ATTACK","ENTER NEXT TRIP","FOLLOW THE ROUTE","RETURN TO ROAD",
                    "I JOBS  Y CARS  J CREW","ENTER LOAD  I OFFERS","Y VIEW OFFER","R RESTART  ESC QUIT","BRAKE TO STOP","F12 SOS","F5 CB    7 TRUCE",
                    "ENTER PICK UP","T COUPLE","T RELEASE","TURN BACK / LIVE FIRE","TAB VIEW MAP"}) {
        p.mesh(); text(line,17,11,pale);
    }
    b.role=scene.meshes.size();
    for (auto line:{"POLICE","MAFIA","RIVAL","DEALER","DRIVER","NO LINK","LEVEL","FITTED","STOCK","SEC","SOS","NEXT","LEFT","RIGHT","AHEAD","TURN BACK","FREIGHT","BAY","MODEL","MAFIA DEMAND","ROADS FOUND"}) {
        p.mesh(); text(line,17,58,alloy);
    }
    b.reply=scene.meshes.size();
    for (auto line:{"OK","EMPTY","LOST","LOCKED","REFUSED","FUNDS","PAID","MOVING","CANCEL","SAME","NO ROAD"}) {
        p.mesh(); text(line,274-12.f*float(std::char_traits<char>::length(line)),58,
                       line==std::string_view("OK") || line==std::string_view("PAID") ? mint : sun);
    }
    b.digits=scene.meshes.size();
    for (int j=0;j<19;++j) for (char c='0';c<='9';++c) {
        p.mesh();
        const int col=j<8 ? j : j<16 ? j-8 : j-11;
        p.glyph(c,178+12.f*float(col),j<8 ? 113.f : j<16 ? 36.f : 81.f,2,j<8 ? white : sun);
    }
    b.end=scene.meshes.size();
    return b;
}

void show_road_panel(TruckFrame& f,const RoadPanel& b,const RoadReading& r,float aspect) {
    const auto scale=2.f/720*std::clamp(aspect,.5f,1.f);
    auto screen=pose(-1+24*scale/aspect,1-316*scale,-.90f);
    screen[0]=scale/aspect;
    screen[5]=scale;
    std::array<unsigned,19> digits{};
    const auto put=[&](unsigned at,unsigned n,std::int64_t v) {
        auto m=static_cast<unsigned>(std::abs(std::clamp<std::int64_t>(v,-99999999,99999999)));
        for (unsigned j=0;j<n;++j) {
            digits[at+n-j-1]=m || !j ? m%10 : 10;
            m/=10;
        }
    };
    put(0,8,r.cash);
    put(8,8,r.amount);
    put(16,3,std::min(r.value,999u));
    auto& cmds=f.frame.commands;
    cmds.erase(std::remove_if(cmds.begin(),cmds.end(),[&](Command& cmd) {
        const auto i=cmd.mesh;
        if (i<b.base || i>=b.end) return false;
        cmd.unlit=true;
        f.transforms.at(i)=screen;
        if (i<=b.base+1) return i==b.base+1 && r.cash>=0;
        const bool zone=r.title==31 || r.title==32 || r.title==34;
        if (i>=b.digits) {
            const auto k=i-b.digits;
            if (zone && k>=80 && (k<160 || r.title==31)) return true;
            return (k>=80 && !r.visible) || k%10!=digits[k/10];
        }
        if (!r.visible) return true;
        if (i>=b.reply) return i-b.reply!=r.reply;
        if (i>=b.role) return i-b.role!=r.role;
        if (i>=b.hint) return i-b.hint!=r.hint;
        if (i>=b.title) return i-b.title!=r.title;
        if (zone && i>=b.base+3) return true;
        const bool income=r.title==27 && r.role==11;
        if (i==b.base+4) return income;
        if (i==b.base+5) return !income;
        return i==b.base+3 && r.amount>=0;
    }),cmds.end());
}

BillPanel append_bill(Scene& scene,const std::string& from,const std::string& to,unsigned kg,bool euro) {
    Painter p(scene);
    BillPanel panel_ids;
    const auto text=[&](const std::string& line,float x,float y,Paint color) {
        for (char c:line) { p.glyph(c,x,y,2,color); x+=12; }
    };
    panel_ids.base=p.mesh();
    p.rect(0,0,292,152,panel);
    p.rect(0,0,5,152,sun,-.01f);
    p.rect(5,119,287,33,petrol,-.01f);
    text(from+" > "+to,17,129,mint);
    text(std::to_string(kg)+" KG",176,129,white);
    text("FUEL",17,56,pale); text("CARGO",17,34,pale); text("TRIP",17,12,pale);
    text("P  /",17,95,alloy);
    text(":",212,95,pale);
    for (int i=0;i<3;++i) p.rect(88,15+22*float(i),185,9,steel,-.01f);
    panel_ids.status=scene.meshes.size();
    for (const auto label:{"ENTER","RUN","PAID","FAILED"}) {
        const auto i=p.mesh()-panel_ids.status;
        text(label,111,95,i==3 ? brake : i==0 ? sun : mint);
    }
    // A warning blinks independently of the clock digits.
    p.mesh(); p.rect(187,89,87,26,red,-.015f);
    p.mesh(); text("-",166,75,brake);
    p.mesh(); p.glyph(euro ? 160 : '$',111,75,2,sun);
    panel_ids.digits=scene.meshes.size();
    for (unsigned i=0;i<17;++i) {
        const float x=i<4 ? 29+12*float(i+i/2) :
                      i<9 ? 176+12*float(i-4+(i>=7 ? 1 : 0)) : 178+12*float(i-9);
        for (char c='0';c<='9';++c) {
            p.mesh(); p.glyph(c,x,i<9 ? 95.f : 75.f,2,i<4 ? mint : i<9 ? white : sun);
        }
    }
    panel_ids.bars=scene.meshes.size();
    for (auto color:{mint,brake,sun,brake,cyan}) {
        p.mesh(); p.rect(0,0,185,9,color,-.02f);
    }
    panel_ids.end=scene.meshes.size();
    return panel_ids;
}

void show_bill(TruckFrame& f,const BillPanel& b,const BillReading& r,float aspect) {
    const auto scale=2.f/720*std::clamp(aspect,0.5f,1.f);
    auto screen=pose(-1+24*scale/aspect,1-176*scale,-.90f);
    screen[0]=scale/aspect; screen[5]=scale;
    const auto ticks=r.tick>=r.deadline ? 0u : r.deadline-r.tick;
    const auto remain=ticks/model::hz;
    // Show completed seconds like F3. The warning still starts at the exact minute.
    const bool late=ticks<=60*model::hz && r.phase==Phase::driving && (r.tick/(model::hz/2))%2==0;
    const unsigned status=r.phase==Phase::offered ? 0u : r.phase==Phase::paid ? 2u : r.phase==Phase::failed ? 3u : 1u;
    std::array<unsigned,17> digit{};
    const auto put=[&](unsigned at,unsigned n,unsigned value,unsigned minimum=1) {
        for (unsigned j=0;j<n;++j) {
            digit[at+n-j-1]=value || j<minimum ? value%10 : 10;
            value/=10;
        }
    };
    put(0,2,std::min(r.place,99u)); put(2,2,std::min(r.total,99u));
    put(4,3,std::min(remain/60,999u),2); put(7,2,remain%60,2);
    const auto amount=std::clamp<std::int64_t>(r.amount,-99999999,99999999);
    put(9,8,static_cast<unsigned>(std::abs(amount)));
    auto& commands=f.frame.commands;
    commands.erase(std::remove_if(commands.begin(),commands.end(),[&](Command& cmd) {
        const auto i=cmd.mesh;
        if (i<b.base || i>=b.end) return false;
        cmd.unlit=true;
        auto& transform=f.transforms.at(i);
        transform=screen;
        if (i>=b.bars) {
            const auto bar=(i-b.bars)/2;
            const double level=std::clamp(bar==0 ? r.fuel : bar==1 ? r.integrity : r.progress,0.,1.);
            if (level<=0 || (bar!=2 && ((i-b.bars)%2==1)!=(level<=(bar ? .5 : .1)))) return true;
            transform=chain(screen,pose(88,59-22*float(bar),0));
            transform[0]*=float(level);
        } else if (i>=b.digits) {
            const auto n=i-b.digits;
            return n%10!=digit.at(n/10);
        } else if (i==b.status+4) return !late;
        else if (i==b.status+5) return amount>=0;
        else if (i>=b.status && i<b.status+4) return i!=b.status+status;
        return false;
    }),commands.end());
}

void show_driver(TruckFrame& f,const Scene& scene,const TruckRig& rig,const TruckPose& p,
                 double distance,bool visible,unsigned lamps) {
    if (rig.outside.empty()) return;
    const auto first=rig.outside.front().mesh;
    auto& commands=f.frame.commands;
    commands.erase(std::remove_if(commands.begin(),commands.end(),[&](Command& cmd) {
        if (cmd.mesh<first || cmd.mesh>rig.outside.back().mesh) return false;
        const auto states=rig.outside.at(cmd.mesh-first).states;
        cmd.unlit=states!=VisualModel::always;
        return !visible || lamps>=32 || !(states&(1u<<lamps));
    }),commands.end());
    if (!visible) return;
    const auto body=pose(float(p.x-scene.origin[0]),float(p.y-scene.origin[1]),
        float(p.z+rig.radius+ride-scene.origin[2]),float(p.yaw));
    const auto clip=chain(f.frame.clip,body);
    for (const auto& link:rig.outside) {
        auto& t=f.transforms.at(link.mesh);
        const auto& q=link.pivot;
        Matrix transform{};
        bool rotate=false;
        if (link.part==VisualModel::upper_rotor || link.part==VisualModel::lower_rotor) {
            const auto angle=float(distance)*(link.part==VisualModel::upper_rotor ? 1.f : -1.f);
            transform=chain(pose(q[0],q[1],q[2],angle),pose(-q[0],-q[1],-q[2]));
            rotate=true;
        } else if (link.part<VisualModel::body && rig.radius>0) {
            auto axle=pose(q[0],q[1],q[2],link.part<2 ? float(p.wheel) : 0.f,float(-distance/rig.radius));
            transform=chain(axle,pose(-q[0],-q[1],-q[2]));
            rotate=true;
        }
        t=rotate ? chain(clip,transform) : clip;
        if (f.record_instances) f.instances.push_back({link.mesh,rotate ? chain(body,transform) : body});
    }
}
} // namespace reht2::presentation
