#pragma once
#include <reht2/assets/provider.hpp>
#include <reht2/model/trip.hpp>
struct AI_Player;

// A contract supplies a route and cargo, without the career's town scripts or VR modules.
class ContractWorld {
public:
    ContractWorld(const reht2::assets::Contract&, const reht2::model::VehicleSpec&);
    ~ContractWorld();
    ContractWorld(const ContractWorld&) = delete;
    ContractWorld& operator=(const ContractWorld&) = delete;

    void step(bool move);
    bool finished() const { return paid || expired; }
    double balance() const;
    reht2::model::TripState pose{};
    double payload = 0, credit = 0;
    bool paid = false, expired = false;

private:
    AI_Player* driver;
    double height;
    void updatePose();
};
