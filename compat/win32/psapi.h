// (ooidget-ui off Windows: stands in for the Windows SDK header of this name - a process's memory, from Mach)
#pragma once
#include "win32ui.h"
#include <cstddef>

struct PROCESS_MEMORY_COUNTERS {
    DWORD cb = 0;
    DWORD PageFaultCount = 0;
    size_t PeakWorkingSetSize = 0, WorkingSetSize = 0, QuotaPeakPagedPoolUsage = 0, QuotaPagedPoolUsage = 0, QuotaPeakNonPagedPoolUsage = 0, QuotaNonPagedPoolUsage = 0, PagefileUsage = 0,
           PeakPagefileUsage = 0;
};
struct PROCESS_MEMORY_COUNTERS_EX : PROCESS_MEMORY_COUNTERS { size_t PrivateUsage = 0; };
// (this process only: the working set its resident size, private bytes its physical footprint - what Activity Monitor shows)
WINBOOL GetProcessMemoryInfo(HANDLE process, PROCESS_MEMORY_COUNTERS* pmc, DWORD cb);
