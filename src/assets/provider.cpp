#include <reht2/assets/provider.hpp>
#include <reht2/formats/rows.hpp>
#include <reht2/formats/wave.hpp>
#include <utility>

namespace reht2::assets {
namespace {
template<class T> T get(base::Result<T> result) {
    if (const auto* d=std::get_if<base::Diagnostic>(&result)) throw *d;
    return std::get<T>(std::move(result));
}
class Imported final : public DriveProvider {
public:
    Imported(const ports::IReadStore& source,const ResourceSet& set) : DriveProvider(set),source_(source) {}
    Catalog catalog() const override { return get(load_catalog(source_)); }
    VehicleLook vehicle(const model::VehicleSpec& spec,unsigned quality,Selection pick) const override {
        return get(load_vehicle(source_,spec.key,spec.slot,quality,pick));
    }
    std::unique_ptr<WorldSource> stream(const Catalog& c) const override {
        return std::make_unique<WorldStream>(source_,c);
    }
    model::RoadChart chart(const Catalog& c) const override { return get(assets::chart(c)); }
    base::Result<model::RoadBank> sounds() const override {
        if (bank_) return *bank_;
        return load_road_sounds(source_);
    }
private:
    const ports::IReadStore& source_;
};

model::BitmapFont bitmap(const std::string& bytes) {
    model::BitmapFont font;
    font.width=5;
    font.height=7;
    font.ink.resize(256*7);
    for (const auto& r:formats::rows("font",bytes,95)) {
        r.size(8);
        const auto code=static_cast<unsigned>(r.number(0,32,126));
        if (font.advance[code]) r.fail("duplicate_glyph");
        font.advance[code]=6;
        for (unsigned i=0;i<7;++i) font.ink[7*code+i]=static_cast<unsigned>(r.number(i+1,0,31));
    }
    if (!font.advance['?']) throw base::Diagnostic{"font",0,"fallback","missing_glyph"};
    for (unsigned i=0;i<256;++i) {
        if (font.advance[i]) continue;
        const unsigned fallback=i>='a' && i<='z' && font.advance[i-32] ? i-32 : '?';
        font.advance[i]=6;
        if (i!=' ') for (unsigned j=0;j<7;++j) font.ink[i*7+j]=font.ink[fallback*7+j];
    }
    return font;
}
}

DriveProvider::DriveProvider(const ResourceSet& set) {
    const auto& files=set.contents;
    if (files.count("font")) ui.font=bitmap(files.at("font"));
    if (files.count("ui")) {
        const auto r=formats::rows("ui",files.at("ui")).front();
        r.size(2);
        ui.mph=r.number(0,0,1)!=0;
        ui.bonnet=r.number(1,0,1)!=0;
    }
    if (files.count("locale")) {
        const auto r=formats::rows("locale",files.at("locale")).front();
        r.size(2);
        if (r.fields[0]!="en" && r.fields[0]!="ru") r.fail("invalid_language");
        ui.english=r.fields[0]=="en";
        if (r.fields[1].empty() || r.fields[1].size()>96) r.fail("invalid_title");
        for (const char c:r.fields[1]) if (static_cast<unsigned char>(c)<32) r.fail("invalid_title");
        ui.title=r.fields[1];
    }
    if (files.count("sounds")) {
        bank_.emplace();
        for (const auto& r:formats::rows("sounds",files.at("sounds"),model::index(model::Cue::count))) {
            if (r.fields.size()<10) r.fail("short_sample");
            auto& clip=bank_->at(static_cast<unsigned>(r.number(0,0,int(model::Cue::count)-1)));
            if (!clip.pcm.empty()) r.fail("duplicate_cue");
            clip.rate=static_cast<unsigned>(r.number(1,8000,48000));
            for (std::size_t i=2;i<r.fields.size();++i)
                clip.pcm.push_back(static_cast<std::int16_t>(r.number(i,-32768,32767)));
        }
    }
    if (files.count("music")) {
        const auto& wav=files.at("music");
        auto data=get(formats::parse_wave("music",{reinterpret_cast<const std::uint8_t*>(wav.data()),wav.size()}));
        music=model::Sample{data.rate,std::move(data.mono)};
    }
}

std::unique_ptr<DriveProvider> native_provider(const ResourceSet&);
std::unique_ptr<DriveProvider> drive_provider(const ports::IReadStore& store,const ResourceSet* set) {
    if (set && set->independent()) return native_provider(*set);
    return std::make_unique<Imported>(store,set ? *set : ResourceSet{});
}
} // namespace reht2::assets
