#pragma once

#include "core/IntTypes.h"

// Noto Sans Regular (OFL), вшит в exe при сборке
extern const uint8 kNotoSansRegular[];
extern const uint32 kNotoSansRegularSize;

#ifdef __ANDROID__
// Поднаборы Oswald (OFL), общие с лаунчером.
extern const uint8 kMobileLatin[];
extern const uint32 kMobileLatinSize;
extern const uint8 kMobileCyrillic[];
extern const uint32 kMobileCyrillicSize;
#endif
