#include "imfw/log_buffer.h"

#include <algorithm>
#include <utility>

namespace imfw {

namespace {

unsigned char ToLowerAscii(unsigned char ch) noexcept {
    return (ch >= 'A' && ch <= 'Z') ? static_cast<unsigned char>(ch - 'A' + 'a') : ch;
}

bool ContainsAsciiCaseInsensitive(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    const auto it =
        std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
            return ToLowerAscii(static_cast<unsigned char>(a)) == ToLowerAscii(static_cast<unsigned char>(b));
        });
    return it != haystack.end();
}

} // namespace

LogBuffer::LogBuffer(std::size_t capacity) : capacity_(capacity > 0 ? capacity : 1) {
}

void LogBuffer::Append(LogLevel level, std::string text) {
    LogEntry entry{};
    entry.time  = std::chrono::system_clock::now();
    entry.level = level;
    entry.text  = std::move(text);

    std::scoped_lock lock(mutex_);
    if (entries_.size() >= capacity_) {
        entries_.pop_front();
    }
    entries_.push_back(std::move(entry));
    ++revision_;
}

void LogBuffer::Clear() {
    std::scoped_lock lock(mutex_);
    entries_.clear();
    ++revision_;
}

std::uint64_t LogBuffer::Revision() const noexcept {
    std::scoped_lock lock(mutex_);
    return revision_;
}

std::size_t LogBuffer::Size() const noexcept {
    std::scoped_lock lock(mutex_);
    return entries_.size();
}

std::size_t LogBuffer::Capacity() const noexcept {
    return capacity_;
}

void LogBuffer::Snapshot(std::vector<LogEntry>& out) const {
    std::scoped_lock lock(mutex_);
    out.assign(entries_.begin(), entries_.end());
}

std::vector<std::size_t> FilterLog(const std::vector<LogEntry>& entries, LogLevel minLevel,
                                   std::string_view text) {
    std::vector<std::size_t> indices;
    indices.reserve(entries.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (static_cast<int>(entries[i].level) < static_cast<int>(minLevel)) {
            continue;
        }
        if (!ContainsAsciiCaseInsensitive(entries[i].text, text)) {
            continue;
        }
        indices.push_back(i);
    }
    return indices;
}

} // namespace imfw
