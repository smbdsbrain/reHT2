#pragma once
#include <reht2/model/font.hpp>

#include <reht2/model/delivery.hpp>
#include <reht2/model/film.hpp>
#include <reht2/model/sight.hpp>
#include <reht2/model/menu.hpp>
#include <reht2/model/trip.hpp>
#include <reht2/model/visual.hpp>
#include <reht2/presentation/view.hpp>
#include <reht2/presentation/hud.hpp>

namespace reht2::presentation {

using Matrix = std::array<float,16>;

struct TruckFrame {
    Frame frame;
    std::vector<Matrix> transforms;
    struct Placement { std::size_t mesh; Matrix transform; };
    bool record_instances=false;
    std::vector<Placement> instances{};
};

// Indices refer to the scene that was passed to append_truck.
struct TruckRig {
    std::size_t body, wheels, shadow, sky, dash, digits, gears, region, progress, lamps, running, reverse;
    float radius;
    struct Binding { std::size_t mesh; unsigned part; model::Vec3 pivot; unsigned states=model::VisualModel::always; };
    std::vector<Binding> outside{},inside{};
    float rear=0,width=0,height=0,front=0;
    std::size_t park=0,pause=0,restart=0;
    SpeedUnit speed=SpeedUnit::kmh;
    float route_metres=0;
};

// The freight overlay and other vehicles precede the player's meshes.
TruckFrame menu_frame(model::Scene&,const model::MenuView&,float aspect,const model::BitmapFont* font=nullptr);
std::size_t append_card(model::Scene&,const TruckCard&);
std::size_t append_page(model::Scene&,const std::vector<std::string>&);
void show_page(TruckFrame&,std::size_t mesh,float aspect);
struct VideoPanel { std::size_t base=0,cursor=0,digits=0,end=0; };
std::size_t append_rec(model::Scene&);
void show_rec(TruckFrame&,std::size_t,float aspect);
VideoPanel append_transport(model::Scene&);
void show_transport(TruckFrame&,const VideoPanel&,unsigned tick,unsigned total,int rate,float aspect);
struct RoadPanel {
    std::size_t base=0,title=0,hint=0,role=0,reply=0,digits=0,end=0;
};
using model::RoadReading;
[[nodiscard]] RoadPanel append_road_panel(model::Scene&,bool euro=false);
void show_road_panel(TruckFrame&,const RoadPanel&,const RoadReading&,float aspect);
struct BillPanel {
    std::size_t base=0,status=0,digits=0,bars=0,end=0;
};
using model::BillReading;
[[nodiscard]] BillPanel append_bill(model::Scene&,const std::string& from,const std::string& to,unsigned kg,bool euro=false);
void show_bill(TruckFrame&,const BillPanel&,const BillReading&,float aspect);
void show_driver(TruckFrame&,const model::Scene&,const TruckRig&,const model::TruckPose&,
                 double distance,bool visible,unsigned lamps);

struct TruckRoute {
    const model::Itinerary* road=nullptr;
    const model::BitmapFont* font=nullptr;
};
[[nodiscard]] TruckRig append_truck(model::Scene& scene, float radius,bool open=false,
                                    PanelUnits units={SpeedUnit::kmh,true,false},
                                    TruckRoute route={});
void install_vehicle(model::Scene&,TruckRig&,model::VisualModel exterior,model::VisualModel cabin);
struct Viewpoint {
    model::Sight sight{};
    const model::RoadWindow* road=nullptr;
    bool parked=false,paused=false,confirm=false;
};
[[nodiscard]] model::Camera chase_camera(const TruckRig&,const model::TripState&,bool bonnet,Viewpoint);
[[nodiscard]] TruckFrame follow(const model::Scene& scene, const TruckRig& rig,
                                const model::TripState& previous, const model::TripState& state,
                                double alpha, float aspect, bool bonnet,
                                const model::WeatherFrame* weather=nullptr,Viewpoint view={});

} // namespace reht2::presentation
