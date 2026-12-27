#ifdef __ANDROID__

#include "platform/Platform.h"

#include <SDL3/SDL.h>

namespace platform {

void PrepareProcess() {
    // Кнопка "назад" приходит игре клавишей, а не закрывает активность
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
}

} // namespace platform

#endif
