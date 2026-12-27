#ifdef __ANDROID__

#include "platform/Platform.h"
#include "platform/TitanKeyboard.h"

#include <SDL3/SDL.h>

namespace platform {

void PrepareProcess() {
    // Кнопка "назад" приходит игре клавишей, а не закрывает активность
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    const bool titan = UsesTitanKeyboard();
    SDL_SetHint(SDL_HINT_ORIENTATIONS, titan ? "Portrait" : "LandscapeLeft LandscapeRight");
    if (titan) SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
}

} // namespace platform

#endif
