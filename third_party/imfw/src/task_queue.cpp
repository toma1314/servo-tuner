#include "detail/task_queue.h"

namespace imfw::detail {

void TaskQueue::Push(std::function<void()> fn) {
    if (!fn) {
        return;
    }
    std::scoped_lock lock(mutex_);
    queue_.push_back(std::move(fn));
}

std::size_t TaskQueue::Drain() {
    std::vector<std::function<void()>> batch;
    {
        std::scoped_lock lock(mutex_);
        if (queue_.empty()) {
            return 0;
        }
        batch.swap(queue_);
    }
    for (auto& fn : batch) {
        if (fn) {
            fn();
        }
    }
    return batch.size();
}

void TaskQueue::Clear() noexcept {
    std::vector<std::function<void()>> discarded;
    {
        std::scoped_lock lock(mutex_);
        discarded.swap(queue_);
    }
}

std::size_t TaskQueue::Size() const noexcept {
    std::scoped_lock lock(mutex_);
    return queue_.size();
}

} // namespace imfw::detail
