#include "../../include/shared/MemoryTracker.hpp"
#include <cstdlib>
#include <cstdio>
#include <new>

namespace {

struct AllocationHeader {
    std::size_t magic;
    std::size_t size;
    bool tracked;
    void* caller;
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
    void* raw = std::malloc(sizeof(AllocationHeader) + size);
    if (raw == nullptr) throw std::bad_alloc();
    AllocationHeader* header = static_cast<AllocationHeader*>(raw);
    header->magic = allocationMagic;
    header->size = size;
    header->tracked = tracking;
    header->caller = __builtin_return_address(0);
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
        if (header->magic == allocationMagic && header->tracked) {
            std::fprintf(stderr, "LIVE size=%zu ptr=%p caller=%p\\n", header->size, static_cast<void*>(header + 1), header->caller);
            ++live;
        }
    }
    return live;
}

// Formats the final allocation report for the application terminal.
std::string MemoryTracker::finalReport() {
    return "allocations: " + std::to_string(allocations) +
           " frees: " + std::to_string(frees) +
           " live: " + std::to_string(liveAllocations());
}

// Starts a fresh tracking interval for one application execution.
void MemoryTracker::reset() {
    allocations = 0;
    frees = 0;
    tracking = true;
}

} // namespace papertrail
