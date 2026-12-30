# servo-tuner

伺服参数整定 + 运动控制卡调试工具。C++20 / Dear ImGui（imfw），Windows x64。

![示波与整定](docs/images/scope.png)

## 功能

| 页面 | 内容 |
| --- | --- |
| 连接与安全 | 选择驱动（仿真轴 / 恒昱 PCI400）和参数目录，设置软限位、速度、跟随误差、转矩上限 |
| 运动调试 | 使能、按住点动、设零、定位、往复跑合、轴状态 |
| 伺服参数 | 读取、暂存修改、差异确认后写入（自动备份、读回校验、失败回滚）、导入备份、EEPROM 固化 |
| 示波与整定 | 单程捕获或实时曲线、与基准对比、响应指标、每轮一条整定建议 |
| 日志 | 全部操作与报警 |

顶栏的“停止”和“急停 (F12)”在所有页面可用。F12 只在本窗口有焦点时有效。
**软件急停不能代替硬件急停回路。**

## 当前状态

| 项目 | 状态 |
| --- | --- |
| 仿真轴 | 完整可用 |
| 恒昱 PCI400 + 松下 A6B | 已实现，只用假板卡测试过，**从未在真机上运行**。上机前按 [验收清单](docs/pci400-commissioning.md) 逐项执行 |
| 雷赛 / 正运动 | 未实现。拿到厂商头文件后按 [扩展说明](docs/architecture.md#新增板卡) 添加 |
| 频响分析 / 自动整定 | 未实现 |

## 构建

Windows（Visual Studio 2026 + vcpkg，需设置 `VCPKG_ROOT`）：

```powershell
cmake --preset windows-vs-x64
cmake --build --preset release
ctest --preset release
```

Linux 上测试核心、驱动和页面（需要 GTest）：

```bash
cmake -G Ninja -B build/linux -DST_FETCH_DEPS=ON -DST_SANITIZE=address,undefined
cmake --build build/linux && ctest --test-dir build/linux -j4
```

Linux 上交叉编译 Windows 程序（MinGW-w64）：

```bash
cmake -G Ninja -B build/win -DCMAKE_BUILD_TYPE=Release -DST_FETCH_DEPS=ON \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/cmake/mingw-w64.cmake
cmake --build build/win
```

使用 PCI400 时，把厂商提供的 x64 `PCI400.dll` 放到程序目录；仓库不分发该文件。

命令行：`--smoke-frames N` 冒烟测试；`--demo-shots <目录>` 用仿真轴自动整定并截图；`--font <文件>` 指定中文字体。
备份保存在程序目录的 `backups/`，因此不要安装到没有写权限的位置。
