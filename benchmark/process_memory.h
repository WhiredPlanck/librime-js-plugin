#pragma once

#include <cstddef>

// Resident and virtual memory of this process. Borrowed from librime-qjs's
// benchmark helper; the benchmark uses the resident figure.
void getMemoryUsage(size_t& vm_usage, size_t& resident_set);
