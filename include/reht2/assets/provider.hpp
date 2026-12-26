#pragma once

#include <reht2/assets/resource_set.hpp>
#include <reht2/assets/roam.hpp>
#include <reht2/assets/sound.hpp>
#include <reht2/model/font.hpp>
#include <reht2/model/weather.hpp>

namespace reht2::assets {
struct Contract {
    model::Itinerary road;
    model::Product product;
    model::RoadSurvey survey;
    std::optional<model::Climate> climate;
    unsigned seed=0;
    std::uint64_t opening=0;
};

struct Interface {
    std::optional<model::BitmapFont> font;
    std::optional<bool> english,mph,bonnet;
    std::string title;
};

// All data returned to the session and renderer use model types. The store
// outlives the provider. The catalog outlives the stream created from it.
class DriveProvider {
public:
    virtual ~DriveProvider()=default;
    virtual Catalog catalog() const=0;
    virtual VehicleLook vehicle(const model::VehicleSpec&,unsigned,Selection) const=0;
    virtual std::unique_ptr<WorldSource> stream(const Catalog&) const=0;
    virtual model::RoadChart chart(const Catalog&) const=0;
    virtual base::Result<model::RoadBank> sounds() const=0;
    virtual const Contract* contract() const { return nullptr; }
    Interface ui;
    std::optional<model::Sample> music;
protected:
    explicit DriveProvider(const ResourceSet&);
    std::optional<model::RoadBank> bank_;
};
std::unique_ptr<DriveProvider> drive_provider(const ports::IReadStore&,const ResourceSet* set);

} // namespace reht2::assets
