#pragma once
#include <reht2/model/wheels.hpp>
#include <map>
#include <optional>
#include <utility>

namespace reht2::model { struct RoadWindow; }
namespace reht2::sim {

struct SurfaceResponse {
    double friction,roughness;
    unsigned row;
};
std::optional<SurfaceResponse> surface(const model::Grip&,model::Tyre,const model::Ground&,
                                      double wear_left,double longitudinal,double transverse) noexcept;
struct Support {
    model::Ground ground{};
    double height=0;
};
class Pavement {
public:
    bool build(std::vector<model::RoadFace> faces);
    std::optional<Support> at(double x,double y,double z) const noexcept;
    std::size_t size() const noexcept { return faces_.size(); }
private:
    std::vector<model::RoadFace> faces_;
    std::map<std::pair<int,int>,std::vector<std::uint32_t>> cells_;
};

struct Wheel {
    double load=0,compression=0,limit=0,force=0,side=0,radians_s=0,angle=0,steer=0;
    unsigned kind=0;
    bool supported=false,locked=false,spinning=false;
};
struct WheelFrame {
    std::array<Wheel,8> wheel{};
    unsigned count=0,support=0,locked=0,spinning=0;
    unsigned abs=0,traction=0,missing=0;
    double acceleration=0,lateral=0,rolling=0;
};
struct BodyMotion {
    double lift=0,rise=0,pitch=0,nod=0,roll=0,rock=0;
    std::array<double,8> rotation{},omega{};
};
struct ContactRequest {
    double mass=0,speed=0,normal=10,thrust=0,brake=0;
    double steer=0,yaw_rate=0,wear_left=1;
    model::Tyre tyres=model::Tyre::standard;
    bool assist=false;
};
using Patch=std::array<std::optional<Support>,8>;
std::optional<WheelFrame> resolve_wheels(const model::WheelRig&,const model::Grip&,const Patch&,
                                         const ContactRequest&,BodyMotion&,model::TimeProfile={}) noexcept;

// At 120 Hz the cab uses the preceding half second of wheel thrust
// and 0.7 seconds of shaft speed. Previewing a sample has no side effects.
struct DriveHistory {
    std::array<double,84> engine{};
    std::array<double,60> axle{};
    unsigned count=0,cursor=0;
    int direction=0;
    double revs(double sample) const noexcept;
    double pull(double sample,int sign) const noexcept;
    void record(double rev,double thrust,int sign) noexcept;
};

// The course mesh and the physical state have one owner per delivery.
// Command sources (keyboard, replay, driver AI) pass through the same contact step.
class RunningGear {
public:
    bool prepare(model::WheelRig,model::Grip,std::vector<model::RoadFace>,bool wet);
    bool prepare_world(model::WheelRig,model::Grip,bool wet);
    void sample_world(const model::TruckPose&,double grade,const model::RoadWindow&,unsigned region) noexcept;
    void sample(const model::TruckPose&,double grade) noexcept;
    bool couple(const model::WheelRig&,const model::TruckPose&,double grade,double axle_kg,
                double speed,double brake_share) noexcept;
    const auto& trailer_frame() const noexcept { return rear_frame_; }
    bool step(ContactRequest,model::TimeProfile) noexcept;
    auto& history() noexcept { return history_; }
    const auto& history() const noexcept { return history_; }
    const auto& rig() const noexcept { return rig_; }
    const auto& frame() const noexcept { return frame_; }
    const auto& motion() const noexcept { return motion_; }
    std::size_t faces() const noexcept { return terrain_.size(); }
    bool wet() const noexcept { return wet_ || moisture_>=1.; }
    double moisture() const noexcept { return wet_ ? 1. : moisture_; }
    void moisture(double level) noexcept { if (level>=0 && level<=1) moisture_=level; }
private:
    unsigned footprint(const model::WheelRig&,const model::TruckPose&,double,Patch&) const noexcept;
    DriveHistory history_{};
    model::WheelRig rear_{};
    Patch rear_patch_{};
    WheelFrame rear_frame_{};
    BodyMotion rear_motion_{};
    double rear_mass_=0,rear_speed_=0,rear_brake_=0;
    unsigned rear_missing_=0;
    model::WheelRig rig_{};
    model::Grip grip_{};
    Pavement terrain_;
    Patch patch_{};
    WheelFrame frame_{};
    BodyMotion motion_{};
    double steer_=0,yaw_rate_=0;
    unsigned missing_=0;
    bool wet_=false;
    double moisture_=0;
};
} // namespace reht2::sim
