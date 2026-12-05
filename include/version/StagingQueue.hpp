#pragma once
#include "Operation.hpp"
#include "../shared/RingQueue.hpp"

namespace papertrail {
class StagingQueue {
private:
    RingQueue<Operation> queue_;
public:
    StagingQueue();
    ~StagingQueue();
    StatusCode stage(const Operation& operation);
    bool get(std::size_t index,Operation& output) const;
    std::size_t count() const;
    bool empty() const;
    void clear();
    void discardLast() noexcept;
    void swapWith(StagingQueue& other) noexcept;
};
}
