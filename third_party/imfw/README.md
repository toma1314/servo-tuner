# imfw — 轻量级 Dear ImGui 类化框架

基于 C++20 + Dear ImGui (1.93.x Docking) + Win32 / DirectX 11 的轻量级桌面工具框架，头文件零 Win32 / D3D11 / `imgui_internal.h` 泄露。

## 快速上手

```cpp
#include <imfw/imfw.h>

class HelloPanel final : public imfw::Panel {
public:
    HelloPanel() : imfw::Panel("hello", "你好", imfw::DockSlot::Center) {}
protected:
    void OnGui() override { ImGui::TextUnformatted("Hello, imfw!"); }
};

class MyApp final : public imfw::Application {
protected:
    void OnStartup() override { Panels().Add<HelloPanel>(); }
};

int main() {
    MyApp app;
    return app.Run();
}
```

## 在新项目中使用

把 [`templates/new-project`](templates/new-project) 复制到新目录即可起步。它用 `FetchContent` 按版本标签拉取本库：

```powershell
cmake --preset windows-vs-x64        # 需要环境变量 VCPKG_ROOT
cmake --build --preset debug
.\build\windows-vs-x64\Debug\my_app.exe
```

- 升级版本：改 `CMakeLists.txt` 里的 `IMFW_TAG`。
- 离线或调试库源码：配置时加 `-DFETCHCONTENT_SOURCE_DIR_IMFW=<本地仓库路径>`，直接使用该目录（忽略标签）。
- 已用 git submodule 管理依赖时，改为 `add_subdirectory(third_party/imgui-framework)` 后链接 `imfw::imfw`。

`examples/demo` 是设备上位机的完整示例，仅供参考。

引入时默认不构建 demo 与测试。vcpkg 清单模式不会读取子目录的 `vcpkg.json`，新项目需自行声明 `imgui`（features：`docking-experimental`、`win32-binding`、`dx11-binding`）。

### 全局配色与度量

在一处定义项目配色，切换深/浅主题与 DPI 变化后依然生效：

```cpp
class MyApp final : public imfw::Application {
public:
    MyApp() {
        imfw::ThemePalettes palettes;                 // 以内置主题为起点
        palettes.dark.accent = ImVec4(0.90f, 0.45f, 0.10f, 1.0f);
        palettes.dark.frameRounding = 6.0f;
        SetPalettes(palettes);
    }
};
```

字体、字号、窗口尺寸、顶栏/状态栏高度在 `imfw::AppConfig` 中设置。

### 统一控件风格

业务代码表达意图，不直接写颜色：

```cpp
using imfw::ui::ButtonVariant;
if (imfw::ui::Button("保存", ButtonVariant::Primary)) { /* ... */ }
if (imfw::ui::Button("急停", ButtonVariant::Danger))  { /* ... */ }
imfw::ui::TextMuted("上次保存 12:00");
```

| 变体 | 用途 |
|---|---|
| `Secondary`（默认） | 普通操作、取消 |
| `Primary` | 当前页面的主操作、选中态 |
| `Success` / `Warning` | 启动、解锁等状态性操作 |
| `Danger` / `DangerOutline` | 破坏性操作、清除报警 |

需要二次确认时使用 `DangerButton`。`ColoredButton` / `OutlineButton` 仅保留给主题之外的特殊配色。

### 控件一览

| 类别 | 控件 |
|---|---|
| 按钮 | `Button`、`DangerButton` |
| 输入 | `TextField`、`NumberField`、`SearchBox`、`FieldMessage`、`*Deferred` |
| 选择 | `Toggle`、`CheckBox`、`RadioGroup`、`SegmentedControl`、`ComboBox` |
| 布局 | `Card`、`KpiCard`、`PropertyGrid`、`Section`、`Toolbar`、`Tabs` |
| 状态 | `StatusBadge`、`StatusPill`、`TextMuted` |

运行 `imfw_gallery` 查看全部控件在两套主题、两种语言下的效果。

### 多语言

内置 `zh-CN`、`en-US`。业务文字注册到同一张表，切换后即时生效，选择保存在 `imgui.ini`：

```cpp
imfw::ActiveLocalization().AddLanguage("en-US", "", {{"app.save", "Save"}});
imfw::ActiveLocalization().AddLanguage("zh-CN", "", {{"app.save", "保存"}});
// 或从 "键=值" 文件加载：LoadLanguageFile("de-DE", "Deutsch", "lang/de.lang")

if (imfw::ui::Button(imfw::Tr("app.save"), imfw::ui::ButtonVariant::Primary)) { }
SetLanguage("en-US");                 // Application 成员
panel.SetTitleKey("app.panel_title"); // 标题随语言刷新；Page 用 SetTitleKeys
```

默认字体覆盖中英文；韩文等需在 `AppConfig::cjkFontPath` 指定含相应字形的字体。

### 图表（可选）

```cmake
set(IMFW_BUILD_PLOT ON)   # 需在 vcpkg 清单中声明 implot
add_subdirectory(third_party/imgui-framework)
target_link_libraries(my_app PRIVATE imfw::imfw imfw::plot)
```

```cpp
imfw::plot::Context    plot;      // OnStartup 创建，OnShutdown 释放
imfw::plot::TimeSeries temp{2000};
temp.Push(t, value);
const std::array series{imfw::plot::Series{"温度", &temp}};
imfw::plot::TrendChart("temp", series, {.xWindow = 30.0});
```

提供 `TrendChart`、`BarChart`；其他图型直接用 ImPlot 接口，外面套 `imfw::plot::ScopedChartStyle`。

## 三层架构

```mermaid
flowchart TB
    App["宿主层: Application (PImpl Win32+DX11, DPI, 字体, 帧循环, ini)"]
    View["视图层: Shell 壳层布局 + Panel 基类 (模板方法) + PanelManager + Page/PageRouter"]
    Util["工具层: RAII 守卫, ThemeTokens, PropertyGrid, DeferredEdit, StatusBadge, DangerButton, LogView"]
    Model["模型层: LogBuffer (零 ImGui 依赖)"]
    App --> View
    View --> Util
    App --> Util
    Util --> Model
```

代码按可移植性分为两个静态库：

| CMake 目标 | 内容 | 平台 |
|---|---|---|
| `imfw_core` | 视图层、工具层、模型层 | 仅依赖 Dear ImGui，可在任意平台无头测试 |
| `imfw` | `Application`、Win32/DX11 宿主、字体、`Texture`、`ImageViewport` | 仅 Windows |

应用只需链接 `imfw`（传递依赖 `imfw_core`）。壳层通过 `src/detail/shell.h` 的 `ShellDelegate` 接口回调宿主。后台线程只写日志时包含 `<imfw/log_buffer.h>` 即可。

## 线程与生命周期规则

- `Application::Post(fn)`：仅限 UI 线程调用，在当前帧结束后执行。
- `Application::PostFromAnyThread(fn)`：线程安全投递并唤醒空闲等待的消息循环；关闭阶段返回 `false`。
- 高频采样数据（如 1kHz 采集）请走业务侧自己的无锁 SPSC RingBuffer，由 UI 每帧拉取，不要逐条 `Post`。
- `imfw::Texture` 必须在 `Application::Run()` 期间（`OnStartup()` 之后）创建，并仅在 UI 线程调用 `Update()`。
- 后台线程 / `Post` 的 lambda 禁止捕获 `Panel* this`，应只捕获值或由 `Application` 持有的共享模型。
- 禁止在 `Application` 派生类构造函数中调用虚函数，初始化请放在 `OnStartup()` 中。
- `Panel::OnGui()` 约定不抛出异常。
- 任一回调抛出异常时，`Run()` 先调用 `OnShutdown()` 并释放全部资源再原样抛出（本次不写 `imgui.ini`）。`OnShutdown()` 须能处理 `OnStartup()` 只完成一部分的情况；硬件释放优先放进成员对象的析构函数（RAII）。

## C# / WPF 概念映射

| imfw (C++20 / ImGui) | C# / WPF |
|---|---|
| `Application` (`OnStartup`/`OnUpdate`/`OnShutdown`) | `App : Application` 生命周期重写 |
| `OnCloseRequested()` 返回 `false` | `Window.Closing` 设置 `e.Cancel = true` |
| `Panel` + `PanelManager` + `DockSlot` | `UserControl` + AvalonDock 停靠布局 |
| 构造函数注入业务 Model 引用 | DI / ViewModel 共享单一事实源（但立即模式无需 `INotifyPropertyChanged`） |
| `Post()` / `PostFromAnyThread()` | `Dispatcher.BeginInvoke()` |
| `Texture` (move-only, 确定性析构) | `WriteableBitmap`（但无 GC 延迟） |
| `ThemeTokens` + `ApplyTheme()` | `ResourceDictionary` 动态主题 |
| `imgui.ini` 自定义 section | 窗口布局与用户偏好持久化 |

## 方案 A：经典工控一体式壳层（推荐默认）

`imfw` 支持在 `AppConfig` 中直接开启固定顶栏总控 + 单列左导航 + 全幅卡片工作区 + 单行底状态栏：

```cpp
imfw::AppConfig cfg{};
cfg.showMainMenuBar   = false;
cfg.headerBarHeightEm = 3.5f;   // 重写 Application::OnHeaderBar()
cfg.statusBarHeightEm = 1.75f;  // 重写 Application::OnStatusBar()
```

- **宿主扩展点**：`Application::OnHeaderBar()`（机台标识、状态胶囊、全局启停/主题切换）、`Application::OnStatusBar()`（PLC/FPS/坐标/时钟）。
- **页面与导航增强**：`Page::Badge()`（`DotWarning` / `DotDanger` / `Count` 角标）与 `Page::OnHeaderRight()`（页头右侧读数）；内置 `imfw::LogPage`（快捷等级胶囊过滤 + 虚拟化三列表格 + 实时条数角标）。
- **工业 UI 控件**：`imfw::ui::Card`（RAII 圆角卡片）、`imfw::ui::KpiCard`、`imfw::ui::StatusPill`、`imfw::ui::ColoredButton`、`imfw::ui::OutlineButton`。

## 多页面与多视图规范（工控标准壳层）

外围常驻 `Panel`（如设备总控台、实时日志）配合中央 `imfw::PageHostPanel`（承载 `imfw::PageRouter` 与多个 `imfw::Page`）构成工控标准多页面工作区：

```cpp
auto& workspace = Panels().Add<imfw::PageHostPanel>(
    "hmi.workspace", "主工作区",
    imfw::PageRouterConfig{imfw::PageNavLayout::LeftSidebar, 10.0f, true},
    imfw::DockSlot::Center);
auto& router = workspace.Router();
router.Add<OverviewPage>(model_);      // group: "生产监控"
router.Add<VisionPage>(*this, model_); // group: "生产监控"
router.Add<ManualPage>(model_);        // group: "工程调试"（支持 CanLeave 安全联锁拦截）
router.Add<RecipePage>(model_);        // group: "工程调试"（支持未保存草稿拦截与回滚）
```

- **职责分级**：可独立停靠/开关的常驻窗格继承 `imfw::Panel`；主工作区互斥切换的业务页面继承 `imfw::Page`（支持 `OnEnter` / `OnLeave` / `CanLeave` / `OnDiscardChanges`）；页面内部 Tab 拆分或可复用控件块写成普通 `SubView` 类（不调 `ImGui::Begin/End`）。
- **导航布局**：支持 `PageNavLayout::LeftSidebar`（宽屏分组侧边栏）与 `PageNavLayout::TopBar`（顶部水平栏）运行时切换。
- **状态持久化**：`Panel::GetPersistedState()` / `ApplyPersistedState()` 自动将当前活动页写入 `imgui.ini` 的 `[imfw][PanelState]` 段。

## 构建与测试

```powershell
cmake --preset windows-vs-x64
cmake --build --preset windows-vs-x64-debug
ctest --preset windows-vs-x64-debug
cmake --build --preset windows-vs-x64-release
```
