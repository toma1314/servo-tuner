# 架构

```
页面 (src/pages)  ── 投递命令 ──▶  AxisSession 工作线程  ──▶  IAxisDriver / IParameterPort
       ▲                              │                         ├─ sim     仿真轴
       └── 不可变快照 + 事件 ─────────┘                         └─ pci400  恒昱板卡
```

- 驱动只由会话的工作线程访问，因此驱动内部不需要加锁。对应 C# 的 `BackgroundService` + `Channel<T>` + 不可变快照。
- 界面每帧读一次快照。ImGui 没有绑定和 `INotifyPropertyChanged`：控件每帧重新声明，状态全部在 `AppModel`。
  “按住点动”因此是每帧调用一次 `JogHold`；150 ms 没有续期（界面卡死、切页）就自动停止。
- 安全检查全部在会话层，界面的按钮禁用只是提示，绕过界面也不能绕过检查。

## 参数写入

暂存 → 备份到文件 → 逐项写入并读回比对 → 任一项失败则倒序回滚。备份失败就不写。
只写驱动器 RAM；EEPROM 固化是独立操作，须断使能并确认。
目录中标为 `forbidden` 的参数（松下 `Pr5.04` / `3504h`）在任何路径都不能写。

## 新增伺服

在 `catalogs/` 增加一个 JSON，不改代码。松下目录由 `tools/make_panasonic_catalog.py` 生成，可作模板。
`role` 把厂商参数映射到通用含义（`position_gain`、`velocity_gain`、`velocity_integral` 等），整定建议和仿真只认 `role`。
范围、单位、数据长度必须查手册，并在 `source` 中写明手册编号。

## 新增板卡

1. 实现 `src/core/driver.h` 中的 `IAxisDriver`；能读写 SDO 时同时实现 `IParameterPort`。
2. 仿照 `pci400_api.h` 用函数表加载 DLL，签名逐条抄自厂商头文件。测试注入假函数表。
3. 在 `DriverKind`、`AppModel::Connect` 和连接页加一项。

脉冲型板卡没有总线参数通道，此时只能使用运动和示波功能。

线索（未核对签名，不能直接使用）：NuGet 上的 `ZMotionSDK` 2.2.3 是第三方封装，内含 `zauxdll.dll`，
可见 `ZAux_BusCmd_SDORead` / `ZAux_BusCmd_SDOWrite` 等导出；雷赛尚未找到官方头文件。

## 整定建议的边界

- 每轮最多改一个参数，建议只进入暂存，不会自动写入。
- 规则：先提高速度环，再提高位置环，最后加前馈；出现啸叫或振荡时退回，并记住不稳定的增益不再尝试。
- 惯量比须先设准，否则速度环增益的 Hz 值没有物理意义。
- 采样约 1 kHz，只能分辨 500 Hz 以下的振荡。更高频的机械共振会混叠成假频率，**不要只凭“残余振荡”设陷波器**；
  “静止纹波”变大而频率异常时，请用厂商软件（如 PANATERM）的高速波形确认。
- PCI400 的曲线由上位机轮询得到，是软实时，不是等间隔硬件采样。捕获中断过长时指标会标为无效。
