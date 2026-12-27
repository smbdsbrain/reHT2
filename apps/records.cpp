#include "records.hpp"

#include "game/config/SchemeConfigLoad.h"
#include "game/road/Way.h"
#include "game/scheme/SchemeNumber.h"
#include "game/scheme/SchemeInterpreter.h"
#include "game/scheme/SchemePair.h"
#include "game/scheme/SchemeString.h"
#include "game/scheme/SchemeSymbol.h"
#include "io/FilePath.h"
#include "third_party/nlohmann/json.hpp"
#include <reht2/adapters/output.hpp>
#include <algorithm>
#include <cmath>
#include <SDL3/SDL_stdinc.h>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace reht2::game {
namespace {
using Json = nlohmann::json;

void check(bool valid, const char* field) {
    if (!valid) throw std::invalid_argument(std::string("invalid resource field: ")+field);
}
std::string text(const std::vector<char>& field) {
    return field.empty() ? "" : FilePath::GameToUtf8(std::string(field.begin(),std::find(field.begin(),field.end(),'\0')));
}
std::string name(const Json& value, size_t limit=127) {
    auto utf8=value.get<std::string>();
    auto s=FilePath::Utf8ToGame(utf8);
    check(s.size()<=limit && s.find('\0')==s.npos && FilePath::GameToUtf8(s)==utf8,"name");
    return s;
}
void assign(std::vector<char>& dest,const std::string& str) {
    dest.assign(str.begin(),str.end());
    dest.push_back(0);
}
Json xyz(const dVector3& v) { return Json::array({v.x,v.y,v.z}); }
dVector3 point(const Json& v) {
    check(v.is_array() && v.size()==3,"coordinates");
    return {v.at(0).get<double>(),v.at(1).get<double>(),v.at(2).get<double>()};
}

Json network(std::string file) {
    Way data;
    check(data.LoadFromFilename(file.data())==0,"network");
    auto rooms=Json::array();
    // The first room is owned by Way itself and has no definition on disk.
    for (auto it=std::next(data.mRooms.begin());it!=data.mRooms.end();++it) {
        auto nodes=Json::array(), edges=Json::array();
        for (auto* p : it->mNodes) {
            Json n={{"id",text(p->mName)},{"flags",p->mFlags},{"position",xyz(p->mPos)}};
            if (p->mHasBasis) for(int i=0;i<3;++i) n["axes"].push_back(xyz(p->mBasis[i]));
            nodes.push_back(std::move(n));
        }
        for (auto* s : it->mSegments) {
            Json edge={{"id",text(s->mName)},{"flags",s->mFlags},{"traffic",s->mTrafficClass},
                       {"shoulder",s->mSideMargin},{"widths",s->mWidth},{"points",Json::array()}};
            for (const auto& p:s->mPoints) edge["points"].push_back(xyz(p));
            edges.push_back(std::move(edge));
        }
        rooms.push_back({{"id",text(it->mName)},{"nodes",std::move(nodes)},{"roads",std::move(edges)}});
    }
    return {{"schema","reht2.roads/1"},{"module",text(data.mModuleName)},{"rooms",std::move(rooms)}};
}

// Only game data values are exported. There is no executable expression evaluator in the reader.
Json value(const SchemeValue& v, int depth=0) {
    check(depth<64,"table nesting");
    switch(static_cast<uint8>(v.mTag)) {
    case kSchemeTagNil: return Json::array();
    case kSchemeTagPair: {
        auto array=Json::array();
        auto tail=v;
        while (tail.mTag==kSchemeTagPair) {
            auto* p=static_cast<SchemePair*>(tail.mObj);
            array.push_back(value(p->mCar,depth+1));
            auto next=p->mCdr;
            tail=next;
        }
        if (tail.mTag!=kSchemeTagNil) return {{"items",std::move(array)},{"tail",value(tail,depth+1)}};
        return array;
    }
    case kSchemeTagBool: return v.mObj!=nullptr;
    case kSchemeTagChar: return {{"character",reinterpret_cast<intptr_t>(v.mObj)}};
    case kSchemeTagString: return text(static_cast<SchemeString*>(v.mObj)->mText);
    case kSchemeTagSymbol: return {{"key",text(static_cast<SchemeSymbol*>(v.mObj)->mName)}};
    case kSchemeTagNumber: {
        const auto* n=static_cast<SchemeNumber*>(v.mObj);
        check(n->mImag==0 && std::isfinite(n->mValue),"number");
        return n->mValue;
    }
    default: throw std::invalid_argument("unsupported table value");
    }
}
SchemeValue parse(const Json& v,int depth=0) {
    check(depth<64,"table nesting");
    if (v.is_boolean()) return Scheme_makeBool(nullptr,v.get<bool>());
    if (v.is_number()) {
        auto* n=new SchemeNumber(1,int32(0));
        n->mValue=v.get<double>();
        return SchemeValue(n);
    }
    if (v.is_string()) {
        auto s=Scheme_makeString();
        assign(static_cast<SchemeString*>(s.mObj)->mText,name(v,16384));
        return s;
    }
    if (v.contains("key")) return Scheme_makeSymbolFromLiteral(nullptr,name(v.at("key"),1024).c_str());
    if (v.contains("character")) return Scheme_makeChar(nullptr,v.at("character").get<int>());
    const auto& items=v.is_array() ? v : v.at("items");
    check(items.is_array() && items.size()<65536,"table rows");
    auto tail=v.is_array() ? SchemeValue{} : parse(v.at("tail"),depth+1);
    for(auto it=items.rbegin();it!=items.rend();++it) {
        auto pair=Scheme_makePair(nullptr,&gSchemeInterpreter);
        auto* p=static_cast<SchemePair*>(pair.mObj);
        p->mCar=parse(*it,depth+1);
        p->mCdr=tail;
        tail=pair;
    }
    return tail;
}
Json document(const std::filesystem::path& path,const char* schema) {
    auto data=adapters::read_file(path,16*1024*1024);
    auto doc=Json::parse(data);
    check(doc.at("schema")==schema,"schema");
    return doc;
}
} // namespace

bool load_layers(const char* alias,std::vector<Layer>& layers) {
    const auto path=record_path(alias,"reht2.layers/1");
    if(path.empty()) return false;
    const auto doc=document(path,"reht2.layers/1");
    for(const auto& row:doc.at("layers")) {
        Layer layer{name(row.at("kind")),name(row.at("id"),63),{}};
        check(layer.kind=="cluster" || layer.kind=="overlay" || layer.kind=="room","layer kind");
        check(layer.kind=="overlay" || !layer.id.empty(),"layer id");
        for(const auto& item:row.at("items"))
            layer.items.emplace_back(name(item.at("kind")),name(item.at("id"),63));
        layers.push_back(std::move(layer));
    }
    return true;
}
bool load_strings(std::vector<std::string>& strings) {
    const auto path=record_path("mess.txt","reht2.strings/1");
    if(path.empty()) return false;
    const auto doc=document(path,"reht2.strings/1");
    const auto& list=doc.at("strings");
    check(list.is_array() && list.size()<=1000,"strings");
    for(const auto& value:list) strings.push_back(name(value,119));
    return true;
}
bool load_settings(const char* alias,std::vector<Section>& sections) {
    const auto path=record_path(alias,"reht2.settings/1");
    if(path.empty()) return false;
    const auto user=settings_profile(alias);
    const auto doc=document(!user.empty() && std::filesystem::exists(user) ? user : path,"reht2.settings/1");
    for(const auto& row:doc.at("sections")) {
        Section section{name(row.at("id"),255),{}};
        for(const auto& kv:row.at("entries"))
            section.entries.emplace_back(name(kv.at(0),255),name(kv.at(1),4096));
        sections.push_back(std::move(section));
    }
    return true;
}

void write_setting(const char* alias,const char* section,const char* key,const char* value) {
    const auto user=settings_profile(alias);
    check(!user.empty(),"settings path");
    std::vector<Section> sections;
    load_settings(alias,sections);
    const auto equal=[](const std::string& lhs,const char* rhs) {
        return SDL_strcasecmp(lhs.c_str(),rhs)==0;
    };
    auto group=std::find_if(sections.begin(),sections.end(),[&](const Section& s){return equal(s.id,section);});
    if (group==sections.end()) {
        if (!key || !value) return;
        sections.push_back({section,{}});
        group=std::prev(sections.end());
    }
    if (!key) sections.erase(group);
    else {
        auto& entries=group->entries;
        auto found=std::find_if(entries.begin(),entries.end(),[&](const auto& cell){return equal(cell.first,key);});
        if (found==entries.end()) {
            if (!value) return;
            entries.emplace_back(key,value);
        } else if (value) found->second=value;
        else entries.erase(found);
    }
    Json records=Json::array();
    for(const auto& item:sections) {
        Json fields=Json::array();
        for(const auto& cell:item.entries)
            fields.push_back({FilePath::GameToUtf8(cell.first),FilePath::GameToUtf8(cell.second)});
        records.push_back({{"id",FilePath::GameToUtf8(item.id)},{"entries",std::move(fields)}});
    }
    const auto bytes=Json{{"schema","reht2.settings/1"},{"sections",std::move(records)}}.dump(2)+"\n";
    adapters::publish(record_path(alias,"reht2.settings/1").parent_path(),user,
        {reinterpret_cast<const std::uint8_t*>(bytes.data()),bytes.size()},
        [](base::ByteView prior){
            const auto doc=Json::parse(prior.data,prior.data+prior.size,nullptr,false);
            return doc.is_object() && doc.value("schema","")=="reht2.settings/1";
        },16*1024*1024);
}

int import_tables() {
    std::string file;
    while (std::getline(std::cin,file)) {
        check(!file.empty() && file[0]!='/' && file.find("..")==file.npos &&
            file.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-./")==file.npos,"input");
        auto ext=std::filesystem::path(file).extension();
        Json out;
        if (ext==".way") out=network(file);
        else {
            check(ext==".sch" || ext==".cnf","table type");
            SchemeValue port;
            check(SchemeConfig_OpenFileOptional(port,file.c_str()),"table file");
            out={{"schema","reht2.table/1"},{"rows",value(SchemeConfig_ReadDatum(port))}};
        }
        std::cout << out.dump(-1,' ',true) << '\n';
    }
    return 0;
}

bool load_table(const char* alias, SchemeValue& data) {
    const auto path=record_path(alias,"reht2.table/1");
    if(path.empty()) return false;
    data=parse(document(path,"reht2.table/1").at("rows"));
    return true;
}
bool load_network(const char* alias, Way& way) {
    const auto path=record_path(alias,"reht2.roads/1");
    if(path.empty()) return false;
    const auto data=document(path,"reht2.roads/1");
    assign(way.mModuleName,name(data.at("module")));
    for(const auto& item:data.at("rooms")) {
        auto& room=way.mRooms.emplace_back(name(item.at("id")).c_str());
        for(const auto& row:item.at("nodes")) {
            auto n=std::make_unique<WayRoomNode>(name(row.at("id")).c_str(),row.at("flags").get<int>());
            n->mPos=point(row.at("position"));
            if (row.contains("axes")) {
                for (int i=0;i<3;++i) n->mBasis[i]=point(row.at("axes").at(i));
                n->mBasis[3]=n->mPos;
                n->mHasBasis=1;
            }
            room.mNodes.push_back(n.release());
        }
        for(const auto& row:item.at("roads")) {
            auto edge=std::make_unique<WaySegmentRecord>(row.at("flags").get<int>());
            edge->mTrafficClass=row.at("traffic").get<int>();
            edge->mSideMargin=row.at("shoulder").get<double>();
            edge->mWidth=row.at("widths").get<std::vector<double>>();
            const auto key=name(row.at("id"),1023);
            if(!key.empty()) assign(edge->mName,key);
            for(const auto& p:row.at("points")) edge->mPoints.push_back(point(p));
            check(edge->mWidth.size()>=2 && edge->mPoints.size()>=
                ((edge->mFlags&WaySegmentRecord::kFlagClassB) ? 4u : 2u),"road samples");
            room.mSegments.push_back(edge.release());
        }
    }
    return true;
}
}
