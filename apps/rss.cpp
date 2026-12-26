#include "view.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

std::uint64_t view::peak_rss() {
#if defined(_WIN32)
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return counters.PeakWorkingSetSize;
#elif defined(__linux__) || defined(__APPLE__)
    rusage usage{};
    if (!getrusage(RUSAGE_SELF, &usage)) {
        const auto peak = static_cast<std::uint64_t>(usage.ru_maxrss);
#ifdef __APPLE__
        return peak;
#else
        return peak * 1024;
#endif
    }
#endif
    return 0;
}
