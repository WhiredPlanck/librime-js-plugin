#include "process_memory.h"

#include <iostream>

#if defined(__GLIBC__)
#include <malloc.h>
#endif
#if defined(__APPLE__)
#include <malloc/malloc.h>
#endif

#ifdef __linux__
#include <unistd.h>

#include <fstream>

void getMemoryUsage(size_t& vm_usage, size_t& resident_set) {
    vm_usage = 0;
    resident_set = 0;

    std::ifstream statm("/proc/self/statm");
    if (!statm) {
        std::cerr << "cannot open /proc/self/statm\n";
        return;
    }
    size_t size = 0;
    size_t resident = 0;
    statm >> size >> resident;
    const long page_size = sysconf(_SC_PAGESIZE);
    vm_usage = size * page_size;
    resident_set = resident * page_size;
}

#elif defined(_WIN32)
// Do not sort these includes; windows.h must come first.
// clang-format off
#include <windows.h>
#include <Psapi.h>
// clang-format on

void getMemoryUsage(size_t& vm_usage, size_t& resident_set) {
    PROCESS_MEMORY_COUNTERS counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters,
                              sizeof(counters))) {
        std::cerr << "cannot read process memory\n";
        vm_usage = 0;
        resident_set = 0;
        return;
    }
    vm_usage = counters.PagefileUsage;
    resident_set = counters.WorkingSetSize;
}

#elif defined(__APPLE__)
#include <mach/mach.h>
#include <unistd.h>

void getMemoryUsage(size_t& vm_usage, size_t& resident_set) {
    vm_usage = 0;
    resident_set = 0;

    task_t task = MACH_PORT_NULL;
    task_basic_info info{};
    mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
    if (task_for_pid(current_task(), getpid(), &task) != KERN_SUCCESS ||
        task_info(task, TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info),
                  &count) != KERN_SUCCESS) {
        std::cerr << "cannot read task memory\n";
        return;
    }
    vm_usage = info.virtual_size;
    resident_set = info.resident_size;
}

#else
#error "unsupported platform"
#endif

void releaseFreeMemory() {
#if defined(__GLIBC__)
    malloc_trim(0);
#elif defined(__APPLE__)
    malloc_zone_pressure_relief(malloc_default_zone(), 0);
#endif
}
