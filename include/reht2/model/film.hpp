#pragma once
#include <reht2/model/delivery.hpp>
#include <reht2/model/devices.hpp>
#include <reht2/model/road_sound.hpp>
#include <reht2/model/sight.hpp>
#include <reht2/model/trip.hpp>
#include <reht2/model/weather.hpp>
#include <string>
#include <vector>

namespace reht2::model {
struct RoadReading {
    std::int64_t cash=0,amount=0;
    unsigned value=0,title=0,hint=0,role=5,reply=11;
    bool visible=false;
};
struct BillReading {
    Phase phase{};
    unsigned place=1,total=1,tick=0,deadline=0;
    std::int64_t amount=0;
    double fuel=0,integrity=0,progress=0;
};

// A model reference is either a TECH slot, a roadside object or the K50.
struct FilmActor {
    enum class Kind : unsigned { vehicle,object,helicopter };
    Kind kind=Kind::vehicle;
    unsigned slot=0,lamps=0;
    TruckPose cab{};
    double travel=0;
};
struct FilmVoice {
    unsigned id=0;
    Cue cue=Cue::pass;
    double gain=0,pan=0,pitch=1;
};
struct FilmSound {
    bool shot=false,bullet=false,pager=false,photo=false,detector=false,fill=false,repair=false,shelter=false;
    double impact=0,side=0,bearing=0,water=0;
    unsigned gas=0,brake=0;
    HornCue horn{};
    Cue reply=Cue::count;
    Fire fire=Fire::clear;
    std::vector<FilmVoice> nearby;
};
// No borrowed render handles, asset bytes, user music, or mutable career data.
struct FilmFrame {
    unsigned tick=0,slot=0,event=0,damage=0,quality=0,level=0;
    std::string room;
    TripState state{};
    bool cabin=false,parked=false,climate=false,job=false,order=false;
    WeatherFrame sky{};
    Sight sight{};
    RoadReading panel{};
    BillReading bill{};
    std::string from,to;
    unsigned kg=0;
    std::int64_t balance=0;
    std::vector<FilmActor> cast;
    FilmSound sound;
};
} // namespace reht2::model
