#include "include/shared/MemoryTracker.hpp"
namespace papertrail { std::size_t MemoryTracker::allocationCount(){return 0;} std::size_t MemoryTracker::freeCount(){return 0;} std::size_t MemoryTracker::liveAllocations(){return 0;} std::string MemoryTracker::finalReport(){return "stub";} void MemoryTracker::reset(){} }
