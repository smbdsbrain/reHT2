#pragma once
#include <reht2/model/display.hpp>
#include <reht2/presentation/truck.hpp>

namespace reht2::presentation {

struct Upload {
    std::uint64_t before=0,after=0;
    unsigned reduced=0;
};
std::optional<Upload> fit_textures(model::Scene&,std::uint64_t bytes,unsigned edge=2048);

enum class Finish { plain,water,glass,paint };
Finish finish(std::string_view name);

struct Inset {
    int left=0,bottom=0,width=0,height=0,side=0;
    model::Camera camera{};
    TruckFrame view{};
};
struct Views {
    // At most one water plane per working set.
    std::optional<TruckFrame> reflection;
    std::vector<Inset> mirrors;
    std::array<unsigned,3> ground{};
};
model::Camera rear_camera(const TruckRig&,const model::TripState&,int side);
enum class TrailKind : unsigned { rubber,dust,fumes,spark,spray,count };
struct Particle {
    TrailKind kind=TrailKind::rubber;
    double x=0,y=0,z=0;
    float vx=0,vy=0,vz=0,direction=0,length=0;
    unsigned life=0,remaining=0;
};
class RoadEffects {
public:
    static constexpr unsigned capacity=240;
    void step(const model::TripState& before,const model::TripState& state,
              const model::WeatherFrame* sky,bool loose,bool wet);
    const auto& particles() const { return particles_; }
    const auto& emitted() const { return emitted_; }
    unsigned live() const noexcept;
private:
    std::array<Particle,capacity> particles_{};
    std::array<unsigned,unsigned(TrailKind::count)> emitted_{};
    double track_=0;
    void add(Particle);
};

class RoadDisplay {
public:
    RoadEffects effects{};
    void prepare(model::Scene&,model::Display);
    Views compose(TruckFrame&,const model::Scene&,const TruckRig&,const model::TripState&,
                  const model::WeatherFrame*,int width,int height,bool cabin,bool overlay) const;
    const auto& finishes() const noexcept { return materials_; }
    std::size_t count(Finish) const noexcept;
    std::size_t world_meshes() const noexcept { return world_; }
    std::optional<float> plane() const noexcept { return water_; }
private:
    model::Display prefs_{};
    std::size_t world_=0,first_=0,limit_=0;
    std::optional<float> water_;
    std::optional<std::size_t> valley_;
    std::size_t tiles_=0;
    std::vector<Finish> materials_;
};
} // namespace reht2::presentation
