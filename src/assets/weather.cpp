#include <reht2/assets/weather.hpp>
#include <reht2/assets/fingerprint.hpp>
#include <reht2/formats/ini.hpp>
#include <charconv>
#include <cmath>

namespace reht2::assets {
namespace {
using namespace model;
using namespace formats;
constexpr auto sky_file="weather.ini",options="truck.ini";
Ini read_ini(const ports::IReadStore& source,const char* path,Fingerprint* hash=nullptr) {
    auto file=source.open(path);
    if (!file) throw base::Diagnostic{path,0,"ini","missing"};
    ports::ByteBuffer bytes;
    if (ports::read_all(*file,ini_limit,bytes)!=ports::IoError::none)
        throw base::Diagnostic{path,0,"ini","read_failed"};
    auto result=parse_ini(path,{bytes.data(),bytes.size()});
    if (auto* problem=std::get_if<base::Diagnostic>(&result)) throw *problem;
    if (hash) for (auto b:bytes) hash->byte(b);
    return std::get<Ini>(std::move(result));
}

struct Group {
    const char* path;
    const Section& fields;
    double value(const std::string& key,double fallback,double low,double high) const {
        auto it=fields.find(key);
        if (it==fields.end()) return fallback;
        const auto& text=it->second.text;
        double v=0;
        const auto end=text.data()+text.size();
        const auto read=std::from_chars(text.data(),end,v,std::chars_format::fixed);
        if (read.ptr!=end || read.ec!=std::errc{} || !(low<=v && v<=high))
            throw base::Diagnostic{path,it->second.offset,key,"invalid_number"};
        return v;
    }
    bool enabled(const char* key) const {
        const auto it=fields.find(key);
        if (it==fields.end() || it->second.text=="on") return true;
        if (it->second.text=="off") return false;
        throw base::Diagnostic{path,it->second.offset,key,"invalid_switch"};
    }
    Rgb color(const std::string& key) const {
        const auto it=fields.find(key);
        if (it==fields.end()) return {};
        const auto bad=base::Diagnostic{path,it->second.offset,key,"invalid_color"};
        std::string_view rest=it->second.text;
        Rgb result{};
        for (auto& channel:result) {
            const auto first=rest.find_first_not_of(" \t");
            if (first==rest.npos) throw bad;
            rest.remove_prefix(first);
            unsigned x=0;
            const auto r=std::from_chars(rest.data(),rest.data()+rest.size(),x);
            if (r.ec!=std::errc{} || x>255) throw bad;
            rest.remove_prefix(static_cast<std::size_t>(r.ptr-rest.data()));
            channel=x/255.;
        }
        if (!rest.empty()) throw bad;
        return result;
    }
};

ClimateZone zone(const Section& fields) {
    const Group g{sky_file,fields};
    ClimateZone z;
    z.sun=g.enabled("sun");
    z.rain=g.enabled("rain");
    z.thunder=g.enabled("thund");
    constexpr const char* names[]={"night","srise","day","sset"};
    constexpr SkyRange fallback[2][2]={{{500,800,1},{800,1300,1}},{{20,100,1},{50,250,1}}};
    for (unsigned w=0;w<2;++w) for (unsigned t=0;t<4;++t) {
        const auto suffix=std::string(w ? "_bad" : "_good")+names[t];
        z.color[w][t]={g.color("fog"+suffix),g.color("sunenv"+suffix),g.color("sunsky"+suffix),
                       g.color("suncld"+suffix),g.color("skyamb"+suffix),g.color("envamb"+suffix),
                       g.color("moon"+suffix)};
        if (t%2) continue;
        const auto& def=fallback[w][t/2];
        auto& range=z.range[w][t/2];
        range.near_m=g.value("fogn"+suffix,def.near_m,0,50000);
        range.far_m=g.value("fogf"+suffix,def.far_m,1,50000);
        range.plane=g.value("frpl"+suffix,def.plane,.01,2.);
        if (range.far_m<=range.near_m) throw base::Diagnostic{sky_file,0,"fog"+suffix,"invalid_range"};
    }
    return z;
}
}

base::Result<model::Climate> load_climate(const ports::IReadStore& source) {
    try {
        Climate data;
        Fingerprint hash;
        auto tables=read_ini(source,sky_file,&hash);
        for (unsigned k=0;k<data.zones.size();++k) {
            const auto name="weather"+std::to_string(k+1);
            const auto it=tables.find(name);
            if (it==tables.end() || it->second.empty()) return base::Diagnostic{sky_file,0,name,"missing_zone"};
            data.zones[k]=zone(it->second);
        }
        auto config=read_ini(source,options);
        const Group effects{options,config["effects"]};
        auto& s=data.settings;
        s.start_seconds=static_cast<unsigned>(std::lround(3600*effects.value("timestart",10,0,24)))%86400;
        s.period_ms=static_cast<unsigned>(std::lround(3600000*effects.value("wtemp",.1,.001,24)));
        s.days=static_cast<unsigned>(effects.value("days",50,0,100));
        s.fair=static_cast<unsigned>(effects.value("weats",60,0,100));
        data.key=hash.value();
        return data;
    } catch (const base::Diagnostic& error) { return error; }
}
} // namespace reht2::assets
