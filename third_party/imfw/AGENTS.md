# imgui-framework 项目约束

- 语言与标准：C++20、CMake Presets + vcpkg 清单模式、`imgui[docking-experimental,win32-binding,dx11-binding]` + `implot` + `gtest`。
- 头文件卫生：`include/imfw/` 下所有公共头严禁出现 `windows.h`、`d3d11.h`、`dxgi.h`、`imgui_internal.h`；内部实现头统一置于 `src/detail/`，公共头目录 `include/imfw/` 不暴露 `detail` 子目录。
- 帧循环与栈平衡：优先使用 `imfw::ui::Scoped*` 守卫与 `Panel` 模板方法；`Begin`/`BeginChild` 无论返回值均须 `End`；`BeginTable`/`BeginPopup*` 仅在返回 `true` 时配对结束。
- 控件风格：按钮一律用 `imfw::ui::Button` + `ButtonVariant`，颜色只来自 `ThemeTokens`；项目配色经 `Application::SetPalettes` 设置，禁止在业务代码中硬编码颜色。
- 界面文字：框架内置文字一律在 `src/i18n.cpp` 登记中英文并用 `Tr()` 取用；可变标题的弹窗与菜单用 `###` 固定 ID。
- DPI 与字体：禁用 `io.ConfigDpiScaleFonts`，统一由 `ApplyTheme(tokens, dpiScale)` 单一拥有缩放；`ScopedFont` 严禁传入 `ImGui::GetFontSize()`。
- 构建验证：
  - `cmake --preset windows-vs-x64`
  - `cmake --build --preset windows-vs-x64-debug`
  - `ctest --preset windows-vs-x64-debug --output-on-failure`
  - `cmake --build --preset windows-vs-x64-release`
- 静态与格式门禁：
  - `python "$env:USERPROFILE\.gemini\config\plugins\peng-vibo-dev-kit\skills\imgui-ui-engineering\scripts\check_imgui_cpp.py" include src examples tests`
  - `clang-format --dry-run --Werror`（覆盖 `include/`、`src/`、`examples/`、`tests/` 下全部 `.h` / `.cpp`）
  - `clang-tidy -p .`（开启 `.clangd` 中配置的检查项，在 MSVC 环境下确认 0 警告 0 错误；IDE 内同步启用 `clangd --clang-tidy`）
- `.clangd` 维护：全局 `Diagnostics` 块须在所有 `If: PathMatch:` 特例块之前。
