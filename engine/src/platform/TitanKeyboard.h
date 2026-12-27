#pragma once

#ifdef __ANDROID__
#include <cstdlib>
#endif

namespace platform {

// MainActivity sets the device profile before loading libmain.so. Default
// bindings stay in the original key space, including in the player's save.
inline bool IsTitanPhone() {
#ifdef __ANDROID__
    static const bool enabled = std::getenv("REHT2_TITAN2") != nullptr;
    return enabled;
#else
    return false;
#endif
}

#ifdef __ANDROID__
inline bool HasTouchScreen() {
    static const char* const flag = std::getenv("REHT2_NO_TOUCH");
    return !flag || *flag != '1';
}

bool UsesTitanKeyboard();
void ApplyTitanKeyboard();
#else
inline bool UsesTitanKeyboard() { return false; }
#endif

} // namespace platform
