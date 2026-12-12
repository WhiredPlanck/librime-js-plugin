#pragma once

#include <cstddef>

// Resident and virtual memory of this process. Borrowed from librime-qjs's
// benchmark helper; the benchmark uses the resident figure.
void getMemoryUsage(size_t& vm_usage, size_t& resident_set);

// Returns free heap pages to the system where the platform supports it. The
// benchmark packs a table before measuring it, and the allocator would
// otherwise keep the packing peak in the resident figure.
void releaseFreeMemory();
