#pragma once

// 日志模型层：零 ImGui 依赖，后台采集/通信线程只需包含本头即可写日志。

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace imfw {

enum class LogLevel : std::uint8_t {
    Trace,
    Debug,
    Info,
    Warn,
    Error,
};

struct LogEntry {
    std::chrono::system_clock::time_point time{};
    LogLevel                              level = LogLevel::Info;
    std::string                           text;
};

// 线程安全的固定容量环形日志缓冲（满则淘汰最旧条目）。
class LogBuffer {
public:
    explicit LogBuffer(std::size_t capacity = 5000);

    void Append(LogLevel level, std::string text);
    void Clear();

    [[nodiscard]] std::uint64_t Revision() const noexcept;
    [[nodiscard]] std::size_t   Size() const noexcept;
    [[nodiscard]] std::size_t   Capacity() const noexcept;

    void Snapshot(std::vector<LogEntry>& out) const;

private:
    std::size_t          capacity_;
    mutable std::mutex   mutex_;
    std::deque<LogEntry> entries_;
    std::uint64_t        revision_ = 0;
};

// ASCII 不区分大小写子串过滤 + 最低等级过滤。
[[nodiscard]] std::vector<std::size_t> FilterLog(const std::vector<LogEntry>& entries, LogLevel minLevel,
                                                 std::string_view text);

} // namespace imfw
