#include "../../include/version/StagingQueue.hpp"
#include <new>
#include <stdexcept>

namespace papertrail {
StagingQueue::StagingQueue() = default;
StagingQueue::~StagingQueue() = default;

StatusCode StagingQueue::stage(const Operation& operation){
    try {
        queue_.push(operation);
        return StatusCode::Success;
    }
    catch(const std::bad_alloc&){ return StatusCode::CapacityExceeded; }
    catch(const std::length_error&){ return StatusCode::CapacityExceeded; }
}

bool StagingQueue::get(std::size_t index,Operation& output) const {
    if(index >= queue_.size())
        return false;
    output = queue_.get(index);
    return true;
}

std::size_t StagingQueue::count() const { return queue_.size(); }
bool StagingQueue::empty() const { return queue_.empty(); }
void StagingQueue::clear(){ queue_.clear(); }
void StagingQueue::discardLast() noexcept { queue_.discardLast(); }
void StagingQueue::swapWith(StagingQueue& other) noexcept { queue_.swapWith(other.queue_); }
}
