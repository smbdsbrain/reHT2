#pragma once
#include "game/economy/DeliveryOrder.h"

class AI_Town;

// A contract may provide measured distances directly. Both sources use the town
// deadline, cargo state and reward rules from the career.
void SetTownOrderBaseValue(TownOrder* order, const AI_Town* from);
void InitTownCargo(DeliveryOrder* order, const TownOrder* cargo, int32 pickupTownId, PositionId pos, double count);
