#pragma once
#include <cstddef>
#include <stdexcept>
#include <limits>

namespace papertrail {
template<class T>
class RingQueue {
private:
    T* data_{};
    std::size_t size_{};
    std::size_t capacity_{};
    std::size_t front_{};

public:
    RingQueue() = default;
    ~RingQueue(){ delete[] data_; }

    RingQueue(const RingQueue& other){
        if(other.capacity_ == 0)
            return;
        T* newData = new T[other.capacity_];
        try {
            for(std::size_t i = 0; i < other.size_; i++)
                newData[i] = other.get(i);
        }
        catch(...){
            delete[] newData;
            throw;
        }
        data_ = newData;
        size_ = other.size_;
        capacity_ = other.capacity_;
    }

    RingQueue(RingQueue&& other) noexcept {
        swapWith(other);
    }

    RingQueue& operator=(const RingQueue& other){
        if(this != &other){
            RingQueue temp(other);
            swapWith(temp);
        }
        return *this;
    }

    RingQueue& operator=(RingQueue&& other) noexcept {
        if(this != &other){
            clear();
            swapWith(other);
        }
        return *this;
    }

    void push(const T& value){
        if(size_ == capacity_){
            if(capacity_ > std::numeric_limits<std::size_t>::max() / 2)
                throw std::length_error("RingQueue capacity exceeded");
            std::size_t newCapacity = capacity_ == 0 ? 4 : capacity_ * 2;
            T* newData = new T[newCapacity];
            try {
                for(std::size_t i = 0; i < size_; i++)
                    newData[i] = get(i);
                newData[size_] = value;
            }
            catch(...){
                delete[] newData;
                throw;
            }
            delete[] data_;
            data_ = newData;
            capacity_ = newCapacity;
            front_ = 0;
            size_++;
            return;
        }
        data_[(front_ + size_) % capacity_] = value;
        size_++;
    }

    bool pop(T& output){
        if(empty())
            return false;
        output = data_[front_];
        data_[front_] = T{};
        front_ = (front_ + 1) % capacity_;
        size_--;
        if(size_ == 0)
            front_ = 0;
        return true;
    }

    // Logical rollback of the most recent append, without copying or allocating.
    // The inactive slot is reused on a later push or destroyed on clear.
    void discardLast() noexcept {
        if(size_ == 0)
            return;
        size_--;
        if(size_ == 0)
            front_ = 0;
    }

    const T& get(std::size_t index) const {
        if(index >= size_)
            throw std::out_of_range("RingQueue index out of range");
        return data_[(front_ + index) % capacity_];
    }

    std::size_t size() const { return size_; }
    bool empty() const { return size_ == 0; }

    void clear(){
        delete[] data_;
        data_ = nullptr;
        size_ = 0;
        capacity_ = 0;
        front_ = 0;
    }

    void swapWith(RingQueue& other) noexcept {
        T* tempData = data_;
        data_ = other.data_;
        other.data_ = tempData;
        std::size_t tempSize = size_;
        size_ = other.size_;
        other.size_ = tempSize;
        std::size_t tempCapacity = capacity_;
        capacity_ = other.capacity_;
        other.capacity_ = tempCapacity;
        std::size_t tempFront = front_;
        front_ = other.front_;
        other.front_ = tempFront;
    }
};
}
