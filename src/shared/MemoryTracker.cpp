#include "../../include/shared/MemoryTracker.hpp"
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>

namespace {

struct alignas(std::max_align_t) AllocationHeader {
    std::size_t magic;
    std::size_t size;
    bool tracked;
    AllocationHeader* next;
};

const std::size_t allocationMagic = static_cast<std::size_t>(0x5041504552545241ULL);
std::size_t allocations = 0;
std::size_t frees = 0;
bool tracking = false;
AllocationHeader* allocationsList = nullptr;

// Allocates a block with a header used by every global allocation overload.
void* allocateBlock(std::size_t size) {
    if (size == 0) size = 1;
    if (size > static_cast<std::size_t>(-1) - sizeof(AllocationHeader)) throw std::bad_alloc();
    void* raw = std::malloc(sizeof(AllocationHeader) + size);
    if (raw == nullptr) throw std::bad_alloc();
    AllocationHeader* header = ::new (raw) AllocationHeader;
    header->magic = allocationMagic;
    header->size = size;
    header->tracked = tracking;
    header->next = allocationsList;
    allocationsList = header;
    if (tracking) ++allocations;
    return header + 1;
}

// Releases a tracked block and updates its free counter exactly once.
void releaseBlock(void* pointer) noexcept {
    if (pointer == nullptr) return;
    AllocationHeader* previous = nullptr;
    AllocationHeader* current = allocationsList;
    while (current != nullptr && current + 1 != pointer) {
        previous = current;
        current = current->next;
    }
    if (current == nullptr) {
        std::free(pointer);
        return;
    }
    if (previous == nullptr) allocationsList = current->next;
    else previous->next = current->next;
    if (current->magic == allocationMagic && current->tracked) ++frees;
    std::free(current);
}

} // namespace

// Provides the scalar global allocation hook used by the application.
void* operator new(std::size_t size) { return allocateBlock(size); }

// Provides the array global allocation hook used by the application.
void* operator new[](std::size_t size) { return allocateBlock(size); }

// Releases a scalar allocation through the tracker.
void operator delete(void* pointer) noexcept { releaseBlock(pointer); }

// Releases an array allocation through the tracker.
void operator delete[](void* pointer) noexcept { releaseBlock(pointer); }

// Releases a scalar allocation with its compiler-provided size.
void operator delete(void* pointer, std::size_t) noexcept { releaseBlock(pointer); }

// Releases an array allocation with its compiler-provided size.
void operator delete[](void* pointer, std::size_t) noexcept { releaseBlock(pointer); }

namespace papertrail {

// Returns the number of tracked allocations since the last reset.
std::size_t MemoryTracker::allocationCount() { return allocations; }

// Returns the number of tracked frees since the last reset.
std::size_t MemoryTracker::freeCount() { return frees; }

// Returns the number of tracked blocks that remain live.
std::size_t MemoryTracker::liveAllocations() {
    std::size_t live = 0;
    for (AllocationHeader* header = allocationsList; header != nullptr; header = header->next) {
        if (header->magic == allocationMagic && header->tracked) ++live;
    }
    return live;
}

// Formats a snapshot without counting temporary report-string allocations.
std::string MemoryTracker::finalReport() {
    const std::size_t allocationSnapshot = allocations;
    const std::size_t freeSnapshot = frees;
    const std::size_t liveSnapshot = liveAllocations();
    char report[128];
    std::snprintf(report, sizeof(report), "allocations: %zu made, %zu freed, %zu live",
                  allocationSnapshot, freeSnapshot, liveSnapshot);
    return report;
}

// Starts a fresh tracking interval for one application execution.
void MemoryTracker::reset() {
    for (AllocationHeader* header = allocationsList; header != nullptr; header = header->next) {
        header->tracked = false;
    }
    allocations = 0;
    frees = 0;
    tracking = true;
}

} // namespace papertrail
