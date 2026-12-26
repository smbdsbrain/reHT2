#include <reht2/formats/wheels.hpp>
#include <reht2/formats/tech.hpp>
#include <reht2/formats/scene.hpp>
#include <reht2/formats/detail/cursor.hpp>
#include <algorithm>
#include <cmath>

namespace reht2::formats {
namespace {
using detail::Cursor;

std::string key(Cursor& c,unsigned width) {
    const auto bytes=c.take(width,"frame.key");
    std::string s;
    for (unsigned j=0;j<width;++j) {
        const auto ch=bytes.data[j];
        if (!ch) break;
        if (ch<32 || ch>126) c.error("frame.key","invalid_ascii");
        s.push_back(static_cast<char>(ch));
    }
    return s;
}
}

base::Result<Mounts> wheel_frames(const std::string& path,base::ByteView bytes) {
    auto h=b3d_header(path,bytes);
    if (const auto* e=std::get_if<base::Diagnostic>(&h)) return *e;
    try {
        Cursor c(path,base::Reader(bytes));
        c.words(6ull+std::get<B3dHeader>(h).material_words,"frame.materials");
        c.expect(111,"frame.begin");
        c.expect(333,"metadata");
        c.words(8,"metadata.name");
        c.expect(0,"metadata.type");
        c.words(11,"metadata.data");
        c.expect(555,"metadata.children");
        c.expect(444,"metadata.end");
        // TRUCKS starts with a table of unparented coordinate frames, followed
        // by the first shape. No vertex or texture buffers are needed.
        Mounts frames;
        for (unsigned i=0;;++i) {
            c.expect(333,"frame.start");
            auto name=key(c,32);
            const auto type=c.word("frame.kind");
            if (type==5) break;
            if (type!=24 || i>=4096) c.error("frame.kind","unsupported_prefix");
            c.words(9,"frame.basis");
            std::array<float,3> xyz{};
            for (float& x:xyz) {
                x=c.real("frame.xyz");
                if (std::abs(x)>10000) c.error("frame.xyz","outside_model");
            }
            c.expect(1,"frame.flags");
            c.expect(0,"frame.children");
            c.expect(555,"frame.children");
            c.expect(444,"frame.end");
            if (name.find("Wheel")!=name.npos && !frames.emplace(name,xyz).second)
                c.error("frame.key","duplicate_wheel");
        }
        if (frames.empty()) c.error("frame","no_wheels");
        return frames;
    } catch (const base::Diagnostic& e) { return e; }
}

base::Result<std::vector<Chassis>> chassis(const std::string& path,base::ByteView bytes) {
    const auto parsed=parse_tech(path,bytes);
    if (const auto* e=std::get_if<base::Diagnostic>(&parsed)) return *e;
    try {
        Cursor t(path,base::Reader(bytes));
        t.take(Tech::header,"tech.header");
        std::vector<Chassis> result;
        for (std::size_t i=0;i<std::get<Tech>(parsed).records.size();++i) {
            Cursor c(path,t.section(Tech::stride,"chassis"));
            Chassis item{};
            // This profile uses a translation-only centre of mass and named mounts.
            for (unsigned j=0;j<9;++j)
                if (c.real("basis")!=(j%4==0 ? 1.f : 0.f)) c.error("basis","unsupported_frame");
            for (auto& x:item.centre) x=c.real("centre");
            c.take(184-48,"body");
            for (auto& x:item.width) {
                x=c.real("width");
                if (x<0 || x>4) c.error("width","out_of_range");
            }
            c.take(300-192,"body");
            for (auto* bits:{&item.driven,&item.steered,&item.braked})
                for (auto& bit:*bits) bit=c.count("wheel.flag",1)!=0;
            c.take(712-396,"body");
            c.expect(0,"fixed_centres");
            c.take(748-716,"body");
            for (auto& x:item.travel) {
                x=c.real("travel");
                if (x<0 || x>4) c.error("travel","out_of_range");
            }
            c.take(860-780,"body");
            c.expect(1,"scene_wheels");
            c.take(1904-864,"body");
            for (auto& x:item.heat) x=c.real("heat");
            c.take(2000-1916,"body");
            for (auto& x:item.saddle) x=c.real("saddle");
            for (auto& x:item.pin) x=c.real("pin");
            c.take(2048-2024,"body");
            item.pin_shift=c.real("pin_shift");
            c.take(2302-2052,"body");
            item.prefix=key(c,20);
            item.cabin=key(c,20);
            if (item.prefix.empty()) c.error("prefix","empty");
            result.push_back(std::move(item));
        }
        return result;
    } catch (const base::Diagnostic& e) { return e; }
}

base::Result<Coefficients> coefficients(const std::string& path,base::ByteView bytes) {
    try {
        Cursor c(path,base::Reader(bytes));
        c.magic("RHTG");
        c.expect(1,"version");
        Coefficients result{};
        for (auto& row:result) for (auto& v:row) {
            v=c.real("coefficient");
            if (v<0 || v>10) c.error("coefficient","out_of_range");
        }
        c.finish("grip");
        return result;
    } catch (const base::Diagnostic& e) { return e; }
}
} // namespace reht2::formats
