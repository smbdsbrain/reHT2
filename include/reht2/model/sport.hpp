#pragma once

#include <reht2/model/circuit.hpp>
#include <reht2/model/terrain.hpp>
#include <memory>

namespace reht2::model {
enum class Sport : unsigned { circuit, trial, ball };
inline constexpr unsigned seats=8;
struct TrialRoute {
    Itinerary road;
    std::array<unsigned,3> ends{}; // station of check, fline, parking, mm
    TruckPose grid{};
};
struct TrialGate {
    double west=0,east=0,south=0,north=0;
};
struct Cushion {
    Fence edge{};
    unsigned award=0;
};
struct Arena {
    Sport sport=Sport::circuit;
    std::uint64_t key=0;
    Circuit track{};
    std::array<TrialRoute,seats> routes{};
    std::array<TrialGate,3> boxes{};
    std::shared_ptr<const Terrain> land{};
    std::vector<Cushion> rink;
    Location centre{};
    double radius=0;
};
struct GameOptions {
    Sport sport=Sport::circuit;
    unsigned direction=1,difficulty=0,traffic=0;
    bool wet=false,night=false;
    bool valid() const noexcept {
        return sport<=Sport::ball && (direction==1 || (direction==2 && sport==Sport::circuit))
            && difficulty<3 && traffic<=100;
    }
};
struct Contestant {
    std::string name;
    unsigned slot=21,paint=0;
};
struct SportInput {
    DriverInput pedals{};
    Turn turn=Turn::centre;
    bool recover=false;
    bool valid() const noexcept { return pedals.valid() && turn>=Turn::centre && turn<=Turn::right; }
};
enum class Stage : unsigned { lobby,loading,countdown,playing,results,closed };
enum class SportEvent : unsigned { none,reverse,miss,gate,lap,finish,bump,out,recover,withdraw,kick,post,goal };
struct Entrant {
    Contestant player{};
    TruckPose pose{};
    double speed=0,travel=0,rpm=0;
    unsigned gear=1;
    unsigned id=0,progress=0,station=0,laps=0,finish=0,penalty=0,score=0,contacts=0,rank=0;
    SportEvent event=SportEvent::none;
    unsigned notice=0;
    bool ready=false,out=false;
    bool active() const noexcept { return id && !out && !finish; }
};
struct Ball {
    double x=0,y=0,vx=0,vy=0,spin=0;
    unsigned owner=0,wait=0,goals=0,award=0;
};
struct SportFrame {
    std::array<Entrant,seats> cars{};
    GameOptions options{};
    Ball ball{};
    Stage stage=Stage::lobby;
    unsigned round=1,tick=0,elapsed=0,winner=0;
    unsigned count() const noexcept {
        unsigned n=0;
        for (const auto& c:cars) if (c.id && !c.out) ++n;
        return n;
    }
};
} // namespace reht2::model
