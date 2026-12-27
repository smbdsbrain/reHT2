#pragma once

struct ImFont;

#ifdef __ANDROID__
namespace mobile {
void OpenControls(bool inPause);
void StepControlsTab(int direction);
void StepGamepadPage(int direction);
bool ControlsOpen();
void DismissControls();
bool HandleControlsEvent(const void* event);
bool CapturesPointer(float x, float y);
void DrawControls(ImFont* font);
void DrawSettings(ImFont* font);
void ApplyControls();
}
#endif
