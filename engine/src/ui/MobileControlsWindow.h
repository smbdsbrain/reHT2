#pragma once

struct ImFont;

#ifdef __ANDROID__
namespace mobile {
void OpenControls(bool inPause);
bool ControlsOpen();
bool HandleControlsEvent(const void* event);
void DrawControls(ImFont* font);
void DrawPauseButtons(ImFont* font);
void ApplyControls();
}
#endif
