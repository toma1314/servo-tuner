#include "pages/page_util.h"
#include "pages/pages.h"

#include <algorithm>

namespace st {

using imfw::ui::ButtonVariant;
using imfw::ui::Em;
using imfw::ui::ScopedDisabled;
using imfw::ui::Status;

void DrawWriteConfirm(AppModel& model) {
    // 弹窗内容来自当前计划，用户确认的就是将要写入的。
    ImGui::SetNextWindowSizeConstraints(ImVec2(Em(34.0f), 0.0f), ImVec2(Em(50.0f), Em(36.0f)));
    if (ImGui::BeginPopupModal(kWriteConfirmId, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto plan = model.params.Plan();
        WrappedMuted(
            "写入前自动备份；逐项读回校验，任一项失败会回滚全部。写入只改驱动器 RAM，断电保留需另行固化。");
        ImGui::Spacing();
        if (ImGui::BeginTable("plan", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH)) {
            ImGui::TableSetupColumn("参数", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("当前", ImGuiTableColumnFlags_WidthFixed, Em(7.0f));
            ImGui::TableSetupColumn("新值", ImGuiTableColumnFlags_WidthFixed, Em(7.0f));
            ImGui::TableHeadersRow();
            for (const WriteItem& w : plan) {
                const ParamDef& d = model.params.Catalog().params[w.index];
                ImGui::TableNextColumn();
                ImGui::Text("%s  %s", d.code.c_str(), d.name.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(Fmt(d.ToDisplay(w.from), d.Decimals(), d.unit.c_str()).c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(Fmt(d.ToDisplay(w.to), d.Decimals(), d.unit.c_str()).c_str());
            }
            ImGui::EndTable();
        }
        ImGui::Spacing();
        const auto blocker = model.WriteBlocker();
        {
            const ScopedDisabled off(blocker.has_value());
            if (imfw::ui::Button("确认写入", ButtonVariant::Primary)) {
                model.WriteStaged();
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (imfw::ui::Button("取消")) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

imfw::PageBadge ParamPage::Badge() const {
    const std::size_t n = m_.params.StagedCount();
    if (n == 0) {
        return {};
    }
    return {imfw::PageBadgeKind::DotWarning, std::to_string(n)};
}

void ParamPage::OnGui() {
    DrawToolbar();
    ImGui::Spacing();
    DrawTable();
}

void ParamPage::DrawToolbar() {
    const Snapshot& s    = m_.snap;
    const bool      idle = s.activity == Activity::Idle && !m_.writing;
    {
        const ScopedDisabled off(!idle || s.status.moving || m_.catalogMismatch);
        if (imfw::ui::Button("全部读取")) {
            m_.ReadParameters();
        }
    }
    ImGui::SameLine();
    {
        const auto           blocker = m_.WriteBlocker();
        const ScopedDisabled off(blocker.has_value());
        const std::string    label = "写入 " + std::to_string(m_.params.StagedCount()) + " 项###write";
        if (imfw::ui::Button(label.c_str(), ButtonVariant::Primary)) {
            ImGui::OpenPopup(kWriteConfirmId);
        }
        if (blocker) {
            Tooltip(blocker->c_str());
        }
    }
    ImGui::SameLine();
    {
        const ScopedDisabled off(m_.params.StagedCount() == 0 || m_.writing);
        if (imfw::ui::Button("放弃修改")) {
            m_.params.UnstageAll();
        }
    }
    ImGui::SameLine(0.0f, Em(1.5f));
    {
        const ScopedDisabled off(!idle);
        if (imfw::ui::Button("备份到文件")) {
            m_.Backup();
        }
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(Em(17.0f));
    if (shownBackups_ != m_.backups) {
        shownBackups_ = m_.backups;
        backupIndex_  = -1; // 列表变化后旧下标会指向别的文件
    }
    imfw::ui::ComboOptions combo;
    combo.filterable = true;
    combo.preview    = "选择备份文件";
    imfw::ui::ComboBox("##backups", backupIndex_, shownBackups_, combo);
    ImGui::SameLine();
    {
        const ScopedDisabled off(!idle || backupIndex_ < 0);
        if (imfw::ui::Button("导入为暂存")) {
            m_.Import(std::filesystem::path(shownBackups_[static_cast<std::size_t>(backupIndex_)]));
        }
        Tooltip("只与设备值比较并暂存差异，不会直接写入");
    }
    ImGui::SameLine(0.0f, Em(1.5f));
    {
        const ScopedDisabled off(!idle || s.status.enabled || !s.info.canSaveParameters || m_.catalogMismatch);
        if (imfw::ui::DangerButton("固化 EEPROM", "把驱动器当前全部参数写入 EEPROM，断电后保留。\n"
                                                  "EEPROM 写入寿命有限，请在整定完成后再执行。")) {
            m_.SaveEeprom();
        }
        Tooltip("须先断使能");
    }

    ImGui::SetNextItemWidth(Em(16.0f));
    (void)imfw::ui::SearchBox("##filter", filter_);
    ImGui::SameLine();
    imfw::ui::CheckBox("只看已修改", onlyStaged_);
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    if (s.activity == Activity::Parameters) {
        ImGui::Text("读取中 %d / %d", s.paramsDone, s.paramsTotal);
    } else {
        imfw::ui::TextMuted(m_.params.Catalog().title.c_str());
        Tooltip(m_.params.Catalog().source.c_str());
    }

    DrawWriteConfirm(m_);
}

void ParamPage::DrawTable() {
    const ParamCatalog&       cat    = m_.params.Catalog();
    constexpr ImGuiTableFlags kFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                                       ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable |
                                       ImGuiTableFlags_SizingStretchProp;
    if (!ImGui::BeginTable("params", 7, kFlags)) {
        return;
    }
    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("编号", ImGuiTableColumnFlags_WidthFixed, Em(4.5f));
    ImGui::TableSetupColumn("名称", ImGuiTableColumnFlags_WidthStretch, 2.0f);
    ImGui::TableSetupColumn("设备值", ImGuiTableColumnFlags_WidthFixed, Em(7.0f));
    ImGui::TableSetupColumn("新值", ImGuiTableColumnFlags_WidthFixed, Em(9.0f));
    ImGui::TableSetupColumn("范围", ImGuiTableColumnFlags_WidthFixed, Em(9.0f));
    ImGui::TableSetupColumn("对象", ImGuiTableColumnFlags_WidthFixed, Em(5.0f));
    ImGui::TableSetupColumn("说明", ImGuiTableColumnFlags_WidthStretch, 3.0f);
    ImGui::TableHeadersRow();

    const bool  editable = m_.snap.activity == Activity::Idle && !m_.writing;
    std::string group;
    for (std::size_t i = 0; i < cat.params.size(); ++i) {
        const ParamDef&   d = cat.params[i];
        const ParamEntry& e = m_.params.Entries()[i];
        if (onlyStaged_ && !e.staged) {
            continue;
        }
        if (!filter_.empty() && d.code.find(filter_) == std::string::npos &&
            d.name.find(filter_) == std::string::npos && d.group.find(filter_) == std::string::npos) {
            continue;
        }
        const imfw::ui::ScopedId id(i);
        if (d.group != group) {
            group = d.group;
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TableNextColumn();
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(imfw::ActiveTokens().info, "%s", group.c_str());
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(d.code.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(d.name.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        if (e.device) {
            ImGui::TextUnformatted(Fmt(d.ToDisplay(*e.device), d.Decimals(), d.unit.c_str()).c_str());
        } else if (!e.error.empty()) {
            imfw::ui::StatusBadge(Status::Alarm, "失败");
            Tooltip(e.error.c_str());
        } else {
            imfw::ui::TextMuted("--");
        }
        ImGui::TableNextColumn();
        if (d.access == ParamAccess::ReadWrite) {
            const ScopedDisabled off(!editable || !e.device);
            double               value = d.ToDisplay(e.staged.value_or(e.device.value_or(d.min)));
            char                 format[8];
            std::snprintf(format, sizeof(format), "%%.%df", d.Decimals());
            imfw::ui::ScopedStyleColor color;
            if (e.staged) {
                color.Push(ImGuiCol_Text, imfw::ActiveTokens().warning);
            }
            ImGui::SetNextItemWidth(-1.0f);
            if (EditNumber("##v", value, nullptr, d.ToDisplay(d.min), d.ToDisplay(d.max), format)) {
                if (const Result r = m_.params.Stage(i, d.ToRaw(value)); !r) {
                    m_.Log(imfw::LogLevel::Warn, r.message);
                }
            }
        } else {
            ImGui::AlignTextToFramePadding();
            imfw::ui::TextMuted(d.access == ParamAccess::Forbidden ? "禁止写入" : "只读");
        }
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        imfw::ui::TextMuted(
            (Fmt(d.ToDisplay(d.min), d.Decimals()) + " ~ " + Fmt(d.ToDisplay(d.max), d.Decimals())).c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        char address[24];
        std::snprintf(address, sizeof(address), "%04Xh", static_cast<unsigned>(d.address.index));
        imfw::ui::TextMuted(address);
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        imfw::ui::TextMuted(d.note.c_str());
        if (!d.note.empty()) {
            Tooltip(d.note.c_str());
        }
    }
    ImGui::EndTable();
}

} // namespace st
