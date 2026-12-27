#ifdef __ANDROID__

#include "platform/Platform.h"
#include "platform/TitanKeyboard.h"

#include "input/ControlsSettings.h"
#include <SDL3/SDL.h>
#include <jni.h>

namespace platform {

void PrepareProcess() {
    // Кнопка "назад" приходит игре клавишей, а не закрывает активность
    SDL_SetHint(SDL_HINT_ANDROID_TRAP_BACK_BUTTON, "1");
    const bool titan = IsTitanPhone();
    SDL_SetHint(SDL_HINT_ORIENTATIONS, titan ? "Portrait" : "LandscapeLeft LandscapeRight");
    if (titan) SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "0");
}

bool UsesTitanKeyboard() {
    return gControlsSettings.titan;
}

void ApplyTitanKeyboard() {
    auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!env || !activity) return;
    jclass cls = env->GetObjectClass(activity);
    jmethodID setLayout = env->GetMethodID(cls, "setTitanLayout", "(Z)V");
    if (setLayout) env->CallVoidMethod(activity, setLayout, static_cast<jboolean>(UsesTitanKeyboard()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        SDL_LogError(SDL_LOG_CATEGORY_INPUT, "Cannot apply Titan keyboard profile");
    }
    env->DeleteLocalRef(cls);
    env->DeleteLocalRef(activity);
}

} // namespace platform

#endif
