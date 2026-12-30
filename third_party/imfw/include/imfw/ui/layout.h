#pragma once

#include "imfw/ui/feedback.h"
#include "imfw/ui/scoped.h"

#include <imgui.h>

namespace imfw::ui {

// 两列「标签 | 控件」表格布局（DPI 自适应宽度）；labelWidthEm <= 0 时取主题度量。
class [[nodiscard]] PropertyGrid {
public:
    explicit PropertyGrid(const char* id, float labelWidthEm = 0.0f);
    ~PropertyGrid() noexcept;

    PropertyGrid(const PropertyGrid&)            = delete;
    PropertyGrid& operator=(const PropertyGrid&) = delete;
    PropertyGrid(PropertyGrid&&)                 = delete;
    PropertyGrid& operator=(PropertyGrid&&)      = delete;

    explicit operator bool() const noexcept { return began_; }

    void Row(const char* label, const char* help = nullptr); // help 非空时悬停显示说明

private:
    bool began_ = false;
};

// 工业圆角卡片容器（RAII：析构无条件 EndChild 后再弹出样式栈）。
class [[nodiscard]] Card {
public:
    explicit Card(const char* id, ImVec2 size = ImVec2(0.0f, 0.0f), bool autoResizeY = false);
    ~Card() noexcept;

    Card(const Card&)            = delete;
    Card& operator=(const Card&) = delete;
    Card(Card&&)                 = delete;
    Card& operator=(Card&&)      = delete;

    explicit operator bool() const noexcept { return open_; }

private:
    ScopedStyleColor colorGuard_;
    ScopedStyleVar   varGuard_;
    bool             open_ = false;
};

// 工业 KPI 指标卡片（标签 + 大字号数值 + 可选语义副文本）。
void KpiCard(const char* id, const char* label, const char* value, const char* subtext = nullptr,
             Status subtextStatus = Status::Offline, float heightEm = 0.0f);

struct SectionOptions {
    bool collapsible = true;
    bool defaultOpen = true;
};

// 带标题的分组；折叠时转换为 false。
class [[nodiscard]] Section {
public:
    explicit Section(const char* title, const SectionOptions& options = {});
    ~Section() noexcept;

    Section(const Section&)            = delete;
    Section& operator=(const Section&) = delete;
    Section(Section&&)                 = delete;
    Section& operator=(Section&&)      = delete;

    explicit operator bool() const noexcept { return open_; }

private:
    bool open_ = true;
};

// 单行工具条：控件之间自行 SameLine()，AlignRight() 之后的控件靠右排列。
class [[nodiscard]] Toolbar {
public:
    explicit Toolbar(const char* id);
    ~Toolbar() noexcept;

    Toolbar(const Toolbar&)            = delete;
    Toolbar& operator=(const Toolbar&) = delete;
    Toolbar(Toolbar&&)                 = delete;
    Toolbar& operator=(Toolbar&&)      = delete;

    void AlignRight(float widthEm);
};

class [[nodiscard]] TabItem {
public:
    explicit TabItem(const char* label);
    ~TabItem() noexcept;

    TabItem(const TabItem&)            = delete;
    TabItem& operator=(const TabItem&) = delete;
    TabItem(TabItem&&)                 = delete;
    TabItem& operator=(TabItem&&)      = delete;

    explicit operator bool() const noexcept { return open_; }

private:
    bool open_ = false;
};

// 页签栏：if (Tabs tabs("id"); tabs) { if (auto item = tabs.Item("名称")) { ... } }
class [[nodiscard]] Tabs {
public:
    explicit Tabs(const char* id);
    ~Tabs() noexcept;

    Tabs(const Tabs&)            = delete;
    Tabs& operator=(const Tabs&) = delete;
    Tabs(Tabs&&)                 = delete;
    Tabs& operator=(Tabs&&)      = delete;

    explicit operator bool() const noexcept { return open_; }

    [[nodiscard]] TabItem Item(const char* label) const { return TabItem(label); }

private:
    bool open_ = false;
};

} // namespace imfw::ui
