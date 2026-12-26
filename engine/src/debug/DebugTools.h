#pragma once
#include "core/common.h"

#include "core/Span.h"

// Инструмент отладочного слоя: флажок в меню и отрисовка каждый кадр, пока включён
struct DebugTool {
    const char* mName;
    bool mEnabled;
    void (*mDraw)();
};

reht2::Span<DebugTool> GetDebugTools();

// Габариты физики машин, сетевая цель и подписи с владельцем
void DrawVehicleDebug();
// Окно состояния сетевой сессии
void DrawNetDebug();
