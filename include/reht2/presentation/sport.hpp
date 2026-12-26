#pragma once
#include <reht2/presentation/truck.hpp>
#include <reht2/model/sport.hpp>

namespace reht2::presentation {
struct SportPin { float x=0,y=0; bool visible=false; };
struct SportRadar {
    static constexpr unsigned samples=23;
    std::array<SportPin,samples> trail{};
    std::array<SportPin,model::seats> cars{};
    SportPin target{};
};
SportRadar sport_radar(const model::Arena&,const model::SportFrame&,unsigned mine);
struct SportPanel {
    std::size_t base=0,status=0,table=0,digits=0,map=0,field=0,trail=0,pins=0,target=0,end=0;
};
SportPanel append_sport(model::Scene&,const model::Arena&,const model::SportFrame&,unsigned mine);
void show_sport(TruckFrame&,const SportPanel&,const model::Arena&,const model::SportFrame&,unsigned mine,bool roster,float aspect);
} // namespace reht2::presentation
