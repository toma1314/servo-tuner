#pragma once

#include "imfw/panel.h"

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace imfw {

enum class PageBadgeKind : std::uint8_t {
    None,
    DotWarning,
    DotDanger,
    Count,
};

struct PageBadge {
    PageBadgeKind kind = PageBadgeKind::None;
    std::string   text;
};

// 工控标准多页面基类：嵌入 PageHostPanel 主工作区内，无独立浮动标题栏。
class Page {
public:
    Page(std::string id, std::string title, std::string group = {});
    virtual ~Page() = default;

    Page(const Page&)            = delete;
    Page& operator=(const Page&) = delete;
    Page(Page&&)                 = delete;
    Page& operator=(Page&&)      = delete;

    [[nodiscard]] const std::string& Id() const noexcept;
    [[nodiscard]] const std::string& Title() const noexcept;
    void                             SetTitle(std::string title);
    [[nodiscard]] const std::string& Group() const noexcept;
    // 标题与分组取自多语言表，切换语言后自动刷新。
    void SetTitleKeys(std::string titleKey, std::string groupKey = {});
    void RefreshLocalizedTitle();

    [[nodiscard]] virtual PageBadge Badge() const { return {}; }
    virtual void                    OnHeaderRight() {}

    virtual void OnEnter() {}
    virtual void OnLeave() {}
    virtual bool CanLeave([[maybe_unused]] std::string& blockReason) const { return true; }
    virtual void OnDiscardChanges() {}
    virtual void OnGui() = 0;

private:
    std::string   id_;
    std::string   title_;
    std::string   group_;
    std::string   titleKey_;
    std::string   groupKey_;
    std::uint64_t titleRevision_ = 0;
};

enum class PageNavLayout : std::uint8_t {
    LeftSidebar,
    TopBar,
};

struct PageRouterConfig {
    PageNavLayout navLayout      = PageNavLayout::LeftSidebar;
    float         sidebarWidthEm = 11.5f;
    bool          showPageHeader = true;
};

enum class NavigateResult : std::uint8_t {
    Switched,
    AlreadyActive,
    Blocked,
    NotFound,
};

// 页面路由器：管理注册、切换拦截、强制回滚、导航栏绘制与持久化活动页 ID。
class PageRouter {
public:
    explicit PageRouter(PageRouterConfig cfg = {});

    template <std::derived_from<Page> T, class... Args> T& Add(Args&&... args) {
        auto page = std::make_unique<T>(std::forward<Args>(args)...);
        if (Find(page->Id()) != nullptr) {
            throw std::invalid_argument("Duplicate page id: " + page->Id());
        }
        const std::size_t newIdx           = pages_.size();
        const bool        matchesPersisted = !persistedActiveId_.empty() && page->Id() == persistedActiveId_;
        T&                ref              = *page;
        pages_.push_back(std::move(page));

        if (!activeIndex_.has_value() || (matchesPersisted && !initialEntered_)) {
            activeIndex_ = newIdx;
        }
        return ref;
    }

    [[nodiscard]] Page*       Find(std::string_view id) noexcept;
    [[nodiscard]] const Page* Find(std::string_view id) const noexcept;

    template <std::derived_from<Page> T> [[nodiscard]] T* FindAs(std::string_view id) noexcept {
        return dynamic_cast<T*>(Find(id));
    }

    template <std::derived_from<Page> T> [[nodiscard]] const T* FindAs(std::string_view id) const noexcept {
        return dynamic_cast<const T*>(Find(id));
    }

    NavigateResult NavigateTo(std::string_view id, bool force = false, bool invokeDiscardOnForce = false);

    [[nodiscard]] Page*                                  ActivePage() noexcept;
    [[nodiscard]] const Page*                            ActivePage() const noexcept;
    [[nodiscard]] std::string_view                       ActivePageId() const noexcept;
    [[nodiscard]] std::size_t                            Count() const noexcept;
    [[nodiscard]] std::span<const std::unique_ptr<Page>> All() const noexcept;

    [[nodiscard]] PageNavLayout NavLayout() const noexcept;
    void                        SetNavLayout(PageNavLayout layout) noexcept;

    void SetPersistedActivePage(std::string id);
    void Render();
    void Clear() noexcept;

private:
    std::optional<std::size_t> FindIndex(std::string_view id) const noexcept;
    void                       EnsureInitialEntered();
    void                       CommitSwitch(std::size_t targetIdx, bool invokeDiscard);
    void                       FlushDeferredSwitch();

    void DrawLeftSidebar();
    void DrawTopBar();
    void DrawContentArea();
    void DrawInterceptModal();

    PageRouterConfig                   config_{};
    std::vector<std::unique_ptr<Page>> pages_;
    std::optional<std::size_t>         activeIndex_;
    bool                               initialEntered_ = false;
    std::string                        persistedActiveId_;

    bool                       deferSwitch_ = false;
    std::optional<std::size_t> deferredTargetIdx_;
    bool                       deferredInvokeDiscard_ = false;

    std::string pendingTargetId_;
    std::string pendingBlockReason_;
    bool        openInterceptPopup_  = false;
    bool        closeInterceptPopup_ = false;
};

// 承载 PageRouter 的主工作区停靠面板（不可关闭、禁止折叠、自动隐藏单窗 Tab 栏）。
class PageHostPanel : public Panel {
public:
    explicit PageHostPanel(std::string id = "imfw.workspace", std::string title = {}, PageRouterConfig cfg = {},
                           DockSlot slot = DockSlot::Center);

    [[nodiscard]] PageRouter&       Router() noexcept;
    [[nodiscard]] const PageRouter& Router() const noexcept;

    [[nodiscard]] std::string GetPersistedState() const override;
    void                      ApplyPersistedState(std::string_view state) override;

protected:
    void                                OnBeforeBegin() override;
    [[nodiscard]] std::optional<ImVec2> CustomWindowPadding() const noexcept override;
    void                                OnGui() override;
    [[nodiscard]] ImGuiWindowFlags      WindowFlags() const noexcept override;

private:
    PageRouter router_;
};

} // namespace imfw
