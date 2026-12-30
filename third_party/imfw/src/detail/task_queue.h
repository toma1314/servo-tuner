#pragma once

#include <cstddef>
#include <functional>
#include <mutex>
#include <vector>

namespace imfw::detail {

// 互斥保护的任务队列：Drain 在锁内 swap 到局部容器、锁外执行，避免持锁回调与死锁。
class TaskQueue {
public:
    void                      Push(std::function<void()> fn);
    std::size_t               Drain();
    void                      Clear() noexcept;
    [[nodiscard]] std::size_t Size() const noexcept;

private:
    mutable std::mutex                 mutex_;
    std::vector<std::function<void()>> queue_;
};

} // namespace imfw::detail
