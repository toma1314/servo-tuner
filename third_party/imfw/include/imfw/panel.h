#pragma once

#include <imgui.h>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace imfw {

enum class DockSlot : std::uint8_t {
    Left,
    Right,
    Bottom,
    Center,
    Floating,
};

// 模板方法基类：非虚 Render() 负责 Begin/End 栈平衡，子类只需重写 OnGui()。
class Panel {
public:
    Panel(std::string id, std::string title, DockSlot slot = DockSlot::Center);
    virtual ~Panel() = default;

    Panel(const Panel&)            = delete;
    Panel& operator=(const Panel&) = delete;
    Panel(Panel&&)                 = delete;
    Panel& operator=(Panel&&)      = delete;

    [[nodiscard]] const std::string& Id() const noexcept;
    [[nodiscard]] const std::string& Title() const noexcept;
    void                             SetTitle(std::string title);
    // 标题取自多语言表，切换语言后自动刷新。
    void                             SetTitleKey(std::string key);
    void                             RefreshLocalizedTitle();
    [[nodiscard]] const std::string& WindowName() const noexcept; // 缓存 "Title###Id"
    [[nodiscard]] DockSlot           Slot() const noexcept;
    [[nodiscard]] bool               IsVisible() const noexcept;
    void                             SetVisible(bool visible);
    [[nodiscard]] bool               IsClosable() const noexcept;

    void Render();

    // 面板自定义持久化状态（供 settings.cpp 序列化至 [imfw][PanelState]）。
    [[nodiscard]] virtual std::string GetPersistedState() const { return {}; }
    virtual void                      ApplyPersistedState([[maybe_unused]] std::string_view state) {}

protected:
    virtual void                                OnBeforeBegin() {}
    [[nodiscard]] virtual std::optional<ImVec2> CustomWindowPadding() const noexcept { return std::nullopt; }
    virtual void                                OnGui() = 0; // 约定不抛异常
    [[nodiscard]] virtual ImGuiWindowFlags      WindowFlags() const noexcept { return 0; }
    void                                        SetClosable(bool closable) noexcept;

private:
    void RebuildWindowName();

    std::string   id_;
    std::string   title_;
    std::string   windowName_;
    std::string   titleKey_;
    std::uint64_t titleRevision_ = 0;
    DockSlot      slot_          = DockSlot::Center;
    bool          visible_       = true;
    bool          closable_      = true;
};

} // namespace imfw
