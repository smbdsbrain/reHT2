#pragma once
#include "third_party/nlohmann/json.hpp"
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace reht2::game {
using Json = nlohmann::json;

inline void require_asset(bool ok,const char* why) {
    if (!ok) throw std::invalid_argument(std::string("invalid reHT2 bundle: ")+why);
}

// Body slices are independent of JSON key order and of the size of the on-disk index.
struct Bundle {
    FILE* file;
    int start=0, size=0;
    Json doc;
    explicit Bundle(FILE* f) : file(f) {}
    bool open(const char* type) {
        if (!file) return false;
        const auto origin=ftell(file);
        unsigned char header[8];
        if (fread(header,1,8,file)!=8 || memcmp(header,"RHP3",4)) {
            fseek(file,origin,SEEK_SET);
            return false;
        }
        auto bytes=header[4]+256u*header[5]+65536u*header[6]+16777216u*header[7];
        require_asset(bytes>0 && bytes<=32*1024*1024,"index size");
        std::vector<char> index(bytes);
        require_asset(fread(index.data(),1,bytes,file)==bytes,"index");
        doc=Json::parse(index);
        require_asset(doc.at("schema")==type,"schema");
        start=static_cast<int>(ftell(file));
        fseek(file,0,SEEK_END);
        const auto length=ftell(file);
        require_asset(start>=0 && length>=start && length<=268435456,"body");
        size=static_cast<int>(length)-start;
        return true;
    }
    int length(const Json& section) const {
        require_asset(section.is_array() && section.size()==2,"slice");
        const auto pos=section.at(0).get<int64_t>(), count=section.at(1).get<int64_t>();
        require_asset(pos>=0 && pos<=size && count>=0 && count<=size-pos,"slice bounds");
        return static_cast<int>(count);
    }
    int offset(const Json& section,int count) const {
        require_asset(length(section)==count,"slice length");
        return start+section.at(0).get<int>();
    }
    void read(const Json& section,void* dest,int count) const {
        require_asset(!fseek(file,offset(section,count),SEEK_SET) &&
                      fread(dest,1,count,file)==static_cast<size_t>(count),"short read");
    }
};
}
