#include "game.hpp"
#include "game/vehicle/VehicleGlobals.h"
#include "game/vehicle/tech/TechData.h"
#include "game/vehicle/tech/TechDataLoader.h"
#include "io/FilePath.h"
#include "third_party/nlohmann/json.hpp"
#include <reht2/adapters/output.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <type_traits>

namespace reht2::game {
namespace {
using Json = nlohmann::json;
enum class Kind { F32, I32, I16, TEXT, PAD };

void require(bool ok, const char* field) {
    if (!ok) throw std::invalid_argument(std::string("invalid vehicle table: ") + field);
}

template<class T>
T number(const Json& value, const char* key) {
    if constexpr (std::is_floating_point_v<T>) {
        if (!value.is_number() && (!std::strcmp(key,"fuelTimeEndurance") ||
            !std::strcmp(key,"loadedTankTime") || !std::strcmp(key,"topSpeedTankTime"))) {
            if (value.is_null()) return std::numeric_limits<T>::quiet_NaN();
            if (value=="infinite") return std::numeric_limits<T>::infinity();
            if (value=="-infinite") return -std::numeric_limits<T>::infinity();
        }
        require(value.is_number() && std::abs(value.get<double>()) <= std::numeric_limits<T>::max(),key);
    } else {
        require(value.is_number_integer() && value.get<double>() >= std::numeric_limits<T>::lowest() &&
                value.get<double>() <= std::numeric_limits<T>::max(),key);
    }
    return value.get<T>();
}

template<Kind K, std::size_t N, class Field>
void field(const Json& row, const char* name, Field& target) {
    static_assert(std::is_trivially_copyable_v<Field>);
    if constexpr (K==Kind::PAD) {
        static_assert(sizeof(target)==N);
        std::memset(&target,0,N);
    } else if constexpr (K==Kind::TEXT) {
        static_assert(sizeof(target)==N);
        const auto text=FilePath::Utf8ToGame(row.at(name).get<std::string>());
        require(text.size()<N && text.find('\0')==text.npos,name);
        std::memset(target,0,N);
        std::memcpy(target,text.data(),text.size());
    } else {
        using Scalar=std::conditional_t<K==Kind::F32,float,
            std::conditional_t<K==Kind::I16,std::int16_t,std::int32_t>>;
        Scalar values[N];
        static_assert(sizeof(target)==sizeof(values));
        const auto& value=row.at(name);
        if constexpr (N==1) values[0]=number<Scalar>(value,name);
        else {
            require(value.is_array() && value.size()==N,name);
            for (std::size_t i=0;i<N;++i) values[i]=number<Scalar>(value.at(i),name);
        }
        std::memcpy(static_cast<void*>(&target),values,sizeof(values));
    }
}

void count(int n, int max) {
    require(n>=0 && n<=max,"record count");
}

template<class T>
void read(const Json& table, T* records, int capacity, int& size, int (&classes)[7]) {
    const auto& rows=table.at("records");
    const auto& bounds=table.at("classes");
    require(rows.is_array() && !rows.empty() && rows.size()<=static_cast<std::size_t>(capacity),"records");
    require(bounds.is_array() && bounds.size()==7,"classes");
    size=static_cast<int>(rows.size());
    for (std::size_t i=0;i<7;++i) classes[i]=number<int>(bounds.at(i),"classes");
    require(classes[0]==0 && classes[6]==size && std::is_sorted(classes,classes+7),"class boundaries");
    for (std::size_t i=0;i<rows.size();++i) {
        const auto& row=rows[i];
        auto& dst=records[i];
#define RHT_VEHICLE(member, key, kind, n) if constexpr (std::is_same_v<T,TechData>) field<Kind::kind,n>(row,#key,dst.member);
#define RHT_PROP(member, key, kind, n) if constexpr (std::is_same_v<T,TechDataAdd>) field<Kind::kind,n>(row,#key,dst.member);
#include <reht2/formats/vehicle_fields.hpp>
#undef RHT_PROP
#undef RHT_VEHICLE
        count(dst.mCornerMarkCount,20);
        count(dst.mCollisionPlaneCount,20);
        if constexpr (std::is_same_v<T,TechData>) {
            count(dst.mGearsCount,14);
            count(dst.mTechClass,5);
            count(dst.mNumWheels,8);
            count(dst.mNumWheelSlots,8);
            count(dst.mTvCameraPosCount,5);
            count(dst.mCornerMarkWCount,4);
            count(dst.mAddColPntsCount,20);
            require(dst.mMass>0 && dst.mWheelRadius>0 && dst.mGearsCount>0,"chassis");
        } else count(dst.mShadowQuadCount,4);
    }
}
} // namespace

int load_vehicle_table() {
    const auto& path=vehicle_table_path();
    if (path.empty()) return 0;
    const auto data=Json::parse(adapters::read_file(path,2*1024*1024));
    require(data.at("schema")=="reht2.vehicles/1","schema");
    read(data.at("vehicles"),gTechData,80,gTechDataCount,gTechClassFirst);
    read(data.at("props"),gTechDataAdd,35,gTechDataAddCount,gTechAddClassFirst);
    return gTechDataCount;
}
} // namespace reht2::game
