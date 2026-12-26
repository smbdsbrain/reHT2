#pragma once
#include <reht2/assets/atlas.hpp>
#include <reht2/assets/catalog.hpp>
#include <reht2/model/chart.hpp>
#include <memory>

namespace reht2::assets {
struct WorldFrame {
    std::shared_ptr<const model::RoadWindow> road;
    model::Scene view;
    unsigned modules=0,unresolved=0,switches=0;
    std::size_t triangles=0;
};
struct WorldOptions {
    unsigned quality=2,level=0,hops=2,event=0;
    bool night=false;
};
// Cubic or lower degree curves, or long sampled polylines. Offset is positive to the right.
model::RoadPoint lane(const formats::Segment&,double fraction,double offset=0);
base::Result<model::Trail> trail(const Catalog&,const std::string& from,const std::string& to);
base::Result<model::RoadChart> chart(const Catalog&);
std::string event_key(unsigned);
Selection appearance(const model::TripState&,unsigned level,unsigned minimum);
class WorldSource {
public:
    virtual ~WorldSource()=default;
    virtual base::Result<WorldFrame> load(const std::string& room,WorldOptions)=0;
    virtual std::size_t reads() const noexcept=0;
    virtual std::size_t drops() const noexcept=0;
};
class WorldStream final : public WorldSource {
    struct Module {
        Library book;
        Package pack;
        std::shared_ptr<const model::Terrain> terrain;
        std::unique_ptr<Source> src;
        bool used=false;
    };
    const ports::IReadStore& source_;
    const Catalog& catalog_;
    std::map<std::string,std::unique_ptr<Module>> cache_;
    std::map<std::string,const formats::Room*> ways_;
    Module& get(const std::string&,unsigned);
    std::size_t reads_=0,drops_=0;
public:
    // The catalog and store must outlive the stream. Room addresses stay stable.
    WorldStream(const ports::IReadStore&,const Catalog&);
    base::Result<WorldFrame> load(const std::string& room,WorldOptions) override;
    std::size_t reads() const noexcept override { return reads_; }
    std::size_t drops() const noexcept override { return drops_; }
};
} // namespace reht2::assets
