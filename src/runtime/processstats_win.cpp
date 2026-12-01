// Windows implementation of processPeakMemoryBytes(); kept in its own
// translation unit so that <windows.h> macros do not leak into other code.
#include "include/runtime/processstats.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>

long long processPeakMemoryBytes() {
    PROCESS_MEMORY_COUNTERS counters;
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) return -1;
    return static_cast<long long>(counters.PeakWorkingSetSize);
}
