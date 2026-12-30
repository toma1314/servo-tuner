#include "imfw/log_panel.h"

#include "imfw/i18n.h"
#include "imfw/theme.h"
#include "imfw/ui/scoped.h"
#include "imfw/ui/widgets.h"

#include <array>
#include <ctime>
#include <format>

namespace imfw {

namespace {

constexpr std::array<const char*, 5> kLevelLabels = {"TRACE", "DEBUG", "INFO", "WARN", "ERROR"};

const char* LevelLabel(LogLevel level) noexcept {
    const std::size_t idx = static_cast<std::size_t>(level);
    return idx < kLevelLabels.size() ? kLevelLabels[idx] : "INFO";
}

ImVec4 LevelColor(LogLevel level) noexcept {
    const ThemeTokens& t = ActiveTokens();
    switch (level) {
    case LogLevel::Trace:
        return t.textMuted;
    case LogLevel::Debug:
        return t.info;
    case LogLevel::Info:
        return t.text;
    case LogLevel::Warn:
        return t.warning;
    case LogLevel::Error:
        return t.danger;
    }
    return t.text;
}

std::string FormatTimestamp(std::chrono::system_clock::time_point tp) {
    const auto        ms = std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()) % 1000;
    const std::time_t rawTime = std::chrono::system_clock::to_time_t(tp);
    std::tm           localTm{};
#if defined(_WIN32)
    localtime_s(&localTm, &rawTime);
#else
    localtime_r(&rawTime, &localTm);
#endif
    return std::format("{:02d}:{:02d}:{:02d}.{:03d}", localTm.tm_hour, localTm.tm_min, localTm.tm_sec,
                       static_cast<int>(ms.count()));
}

} // namespace

LogView::LogView(std::shared_ptr<LogBuffer> buffer) : buffer_(std::move(buffer)) {
}

void LogView::RefreshView() {
    if (!buffer_) {
        snapshot_.clear();
        filteredIndices_.clear();
        dirty_ = false;
        return;
    }

    const std::uint64_t rev = buffer_->Revision();
    if (!dirty_ && rev == lastRevision_ && minLevel_ == lastMinLevel_ && lastFilter_ == filterBuf_.data()) {
        return;
    }

    buffer_->Snapshot(snapshot_);
    lastRevision_    = rev;
    lastMinLevel_    = minLevel_;
    lastFilter_      = filterBuf_.data();
    filteredIndices_ = FilterLog(snapshot_, minLevel_, lastFilter_);
    dirty_           = false;
}

void LogView::Draw() {
    const ThemeTokens& t = ActiveTokens();

    static constexpr std::array<const char*, 4> kFilterLabels = {"ALL", "INFO", "WARN", "ERROR"};
    static constexpr std::array<LogLevel, 4> kFilterLevels = {LogLevel::Trace, LogLevel::Info, LogLevel::Warn,
                                                              LogLevel::Error};
    int                                      selected      = 0;
    for (std::size_t i = 0; i < kFilterLevels.size(); ++i) {
        if (minLevel_ == kFilterLevels[i]) {
            selected = static_cast<int>(i);
        }
    }
    if (ui::SegmentedControl("##level", selected, kFilterLabels, 4.2f)) {
        minLevel_ = kFilterLevels[static_cast<std::size_t>(selected)];
        dirty_    = true;
    }

    ImGui::SameLine();
    {
        const ui::ScopedItemWidth width(ui::Em(14.0f));
        if (ImGui::InputTextWithHint("##filter", Tr("imfw.log.search"), filterBuf_.data(), filterBuf_.size())) {
            dirty_ = true;
        }
    }
    ImGui::SameLine();
    ui::CheckBox(Tr("imfw.log.autoscroll"), autoScroll_);
    ImGui::SameLine();
    if (ui::Button(Tr("imfw.log.clear")) && buffer_) {
        buffer_->Clear();
        dirty_ = true;
    }

    ImGui::Spacing();
    RefreshView();

    constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                                           ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit;

    if (ImGui::BeginTable("##log_table", 3, tableFlags)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(Tr("imfw.log.time"), ImGuiTableColumnFlags_WidthFixed, ui::Em(8.2f));
        ImGui::TableSetupColumn(Tr("imfw.log.level"), ImGuiTableColumnFlags_WidthFixed, ui::Em(4.6f));
        ImGui::TableSetupColumn(Tr("imfw.log.message"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();

        const bool wasAtBottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 2.0f;

        if (filteredIndices_.empty()) {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(2);
            const ui::ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
            ImGui::TextUnformatted(snapshot_.empty() ? Tr("imfw.log.empty") : Tr("imfw.log.no_match"));
        } else {
            ImGuiListClipper clipper;
            clipper.Begin(static_cast<int>(filteredIndices_.size()));
            while (clipper.Step()) {
                for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                    const LogEntry&   entry = snapshot_[filteredIndices_[static_cast<std::size_t>(row)]];
                    const std::string ts    = FormatTimestamp(entry.time);

                    ImGui::TableNextRow();
                    ImGui::TableSetColumnIndex(0);
                    {
                        const ui::ScopedStyleColor muted(ImGuiCol_Text, t.textMuted);
                        ImGui::TextUnformatted(ts.c_str());
                    }
                    ImGui::TableSetColumnIndex(1);
                    {
                        const ui::ScopedStyleColor lvlColor(ImGuiCol_Text,
                                                            ReadableForeground(LevelColor(entry.level), t));
                        ImGui::TextUnformatted(LevelLabel(entry.level));
                    }
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextUnformatted(entry.text.c_str());
                }
            }
        }

        if (autoScroll_ && wasAtBottom && !filteredIndices_.empty()) {
            ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndTable();
    }
}

LogPanel::LogPanel(std::shared_ptr<LogBuffer> buffer, std::string id, std::string title, DockSlot slot)
    : Panel(std::move(id), std::move(title), slot), view_(std::move(buffer)) {
    if (Title().empty()) {
        SetTitleKey("imfw.log");
    }
}

void LogPanel::OnGui() {
    view_.Draw();
}

LogPage::LogPage(std::shared_ptr<LogBuffer> buffer, std::string id, std::string title, std::string group)
    : Page(std::move(id), std::move(title), std::move(group)), buffer_(buffer), view_(std::move(buffer)) {
    if (Title().empty()) {
        SetTitleKeys("imfw.log");
    }
}

PageBadge LogPage::Badge() const {
    return PageBadge{PageBadgeKind::Count, std::to_string(buffer_ ? buffer_->Size() : 0)};
}

void LogPage::OnGui() {
    ui::Card card("##log_card", ImVec2(0.0f, 0.0f));
    if (card) {
        view_.Draw();
    }
}

} // namespace imfw
