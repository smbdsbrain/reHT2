#include "game/blocks/collision/ShapeParams.h"

#include "io/GameFile.h"

// 0x5F9240 - флаги, параметр, счетчик и blob из mValueCount int-значений;
// возвращает mValueCount
int ShapeParams::ReadFromFile(BlockSource f) {
    mFlags      = f.integer();
    mParam      = f.integer();
    mValueCount = f.integer();
    if (mValueCount) {
        mValues = new int32[mValueCount];
        for (int32 i = 0; i < mValueCount; ++i) mValues[i] = f.integer();
    }
    return mValueCount;
}
