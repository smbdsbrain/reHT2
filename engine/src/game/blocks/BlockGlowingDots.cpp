#include "game/blocks/BlockGlowingDots.h"

#include "graphics/Renderer.h"
#include "graphics/scene3d/Scene3D.h"
#include "io/GameFile.h"

BlockGlowingDots::BlockGlowingDots(const char* name)
    : BlockBase(name, BlockType::GlowingDots) {
    mVerticesCount   = 0;
    mVertices        = nullptr;
    mMaterial.mDepth = scene3d::DepthMode::TestWrite;
}

BlockGlowingDots::~BlockGlowingDots() {
    delete[] mVertices;
}

// 0x5FA7F0
// Формат: bounding-сфера, int (читается и отбрасывается), счетчик точек,
// затем на каждую точку Vector3 + цвет (4x uint8)
int BlockGlowingDots::ReadFromFile(BlockSource f, void* data1, void* data2) {
    f.vector4(mPos);
    f.integer(); // не используется

    mVerticesCount = f.integer();
    mVertices      = new scene3d::ColorVertex[mVerticesCount];

    for (int32 i = 0; i < mVerticesCount; ++i) {
        f.vector(mVertices[i].pos);
        mVertices[i].color = f.integer();
    }

    return 1;
}

// 0x5FA960
int BlockGlowingDots::Render(int renderFlags, Renderer* renderer) {
    if (renderFlags & (kDrawDepthOnly | kDrawNoEffects)) {
        return 0;
    }

    if (!renderer->IsPointVisible(&mPos)) {
        return 0;
    }
    if (!BlockBase::Render(renderFlags, renderer)) {
        return 0;
    }

    if (mVerticesCount) {
        scene3d::DynamicDraw draw;
        draw.mTopology    = rhi::Topology::Points;
        draw.mVertices    = mVertices;
        draw.mVertexCount = static_cast<uint32>(mVerticesCount);

        rhi::CountEffectDraw(rhi::kEffectGlow, draw.mVertexCount);
        gScene3D.DrawDynamic(mMaterial, draw);
    }

    return 1;
}
