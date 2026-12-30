#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace imfw::plot {

// 固定容量的 (x, y) 环形缓冲，满后覆盖最旧的点。仅限 UI 线程；
// 采集线程请先写入业务侧队列，再由 UI 每帧取出 Push。
class TimeSeries {
public:
    explicit TimeSeries(std::size_t capacity = 2000) : capacity_(std::max<std::size_t>(1, capacity)) {
        xs_.reserve(capacity_);
        ys_.reserve(capacity_);
    }

    void Push(double x, double y) {
        if (xs_.size() < capacity_) {
            xs_.push_back(x);
            ys_.push_back(y);
            return;
        }
        xs_[oldest_] = x;
        ys_[oldest_] = y;
        oldest_      = (oldest_ + 1) % capacity_;
    }

    void Clear() noexcept {
        xs_.clear();
        ys_.clear();
        oldest_ = 0;
    }

    [[nodiscard]] std::size_t   Size() const noexcept { return xs_.size(); }
    [[nodiscard]] std::size_t   Capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t   Offset() const noexcept { return oldest_; } // 最旧点的下标
    [[nodiscard]] const double* Xs() const noexcept { return xs_.data(); }
    [[nodiscard]] const double* Ys() const noexcept { return ys_.data(); }

    [[nodiscard]] double LatestX() const noexcept {
        return xs_.empty() ? 0.0 : xs_[(oldest_ + xs_.size() - 1) % xs_.size()];
    }

private:
    std::size_t         capacity_;
    std::size_t         oldest_ = 0;
    std::vector<double> xs_;
    std::vector<double> ys_;
};

} // namespace imfw::plot
