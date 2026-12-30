#pragma once

#include "imfw/log_buffer.h"
#include "imfw/page.h"
#include "imfw/panel.h"

#include <array>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace imfw {

// 可复用日志视图组件（等级快捷胶囊过滤 + 搜索 + 虚拟化三列表格）。
class LogView {
public:
    explicit LogView(std::shared_ptr<LogBuffer> buffer);

    void Draw();

private:
    void RefreshView();

    std::shared_ptr<LogBuffer> buffer_;
    std::vector<LogEntry>      snapshot_;
    std::vector<std::size_t>   filteredIndices_;
    std::uint64_t              lastRevision_ = 0;
    LogLevel                   minLevel_     = LogLevel::Trace;
    LogLevel                   lastMinLevel_ = LogLevel::Trace;
    std::array<char, 128>      filterBuf_{};
    std::string                lastFilter_;
    bool                       dirty_      = true;
    bool                       autoScroll_ = true;
};

class LogPanel : public Panel {
public:
    explicit LogPanel(std::shared_ptr<LogBuffer> buffer, std::string id = "imfw.log", std::string title = {},
                      DockSlot slot = DockSlot::Bottom);

protected:
    void OnGui() override;

private:
    LogView view_;
};

// 内置日志页面：嵌入 PageRouter，侧边栏自动显示实时条数角标。
class LogPage : public Page {
public:
    explicit LogPage(std::shared_ptr<LogBuffer> buffer, std::string id = "imfw.log_page",
                     std::string title = {}, std::string group = {});

    [[nodiscard]] PageBadge Badge() const override;
    void                    OnGui() override;

private:
    std::shared_ptr<LogBuffer> buffer_;
    LogView                    view_;
};

} // namespace imfw
