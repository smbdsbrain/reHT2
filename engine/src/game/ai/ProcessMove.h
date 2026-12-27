#pragma once
#include "game/ai/PlayerId.h"

// The same non-VR lane and route step for the full world and small contract worlds.
void ProcessMove(PlayerId player, bool stopped = false);
