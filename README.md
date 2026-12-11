# WMSSTV — 面向 Windows Mobile / WinCE 的复古全能数字模式与 SSTV 电台软件

[English](README.en.md) | **简体中文**

**WMSSTV** 是一款面向复古掌机平台（**Windows Mobile 6.x / Windows Mobile 5.0 / Windows CE 5.0，ARMV4I**）以及 **Win32 (x86)** 桌面的开源业余无线电全能数字模式与 **SSTV（慢扫描电视）** 收发软件，基于经典的 **PocketDigi 1.0.12**（GPLv2）进行现代化模块化重构与功能扩展。

项目在完整保留 PocketDigi 原有全部短波数字模式（PSK31/63/125、RTTY、CW、MFSK16/8、Olivia/Contestia/RTTYM、Feld-Hell/FM-Hell、Throb/ThrobX、AX.25、RSID 与实时瀑布图）的基础上，面向老设备硬件与系统约束打造稳健的基础设施，并分阶段引入高可靠实时音频引擎与固定点 SSTV 图像收发能力。

---

## 核心设计目标与平台兼容性

- **单一 ARMV4I 二进制通吃 WM6 / WM5 / CE5**：
  - 使用 Visual Studio 2008 (`VC++ 9.0`) 与 Windows Mobile 6 Professional SDK 编译，显式指定 `/SUBSYSTEM:WINDOWSCE,5.00`，同一份 EXE 可在 CE 5.0 (`5.00`)、WM 5.0 (`5.01`) 与 WM 6.x (`5.02`) 上运行。
  - **静态链接 CRT (`/MT`)，零 MFC 依赖**：不依赖目标机可能缺失的 `MSVCR90.dll` / `MFC90U.dll`。
  - **零静态 `aygshell.lib` / `imaging.lib` 依赖**：通过 [wm_shell_compat](src/platform/wm_shell_compat.cpp) 在运行时 `LoadLibrary("aygshell.dll")` + `GetProcAddress` 动态探测（兼容 WM 序数导出），在无 `aygshell.dll` 的纯 CE 5.0 上自动降级至标准 `CommandBar`。
  - **原生高 DPI 清晰显示**：资源脚本内置 `HI_RES_AWARE CEUX { 1 }`，在 VGA (480×640) / WVGA (480×800) 屏幕上点对点渲染。
- **32 MB Slot-0 虚拟内存与 64 KiB 栈安全**：
  - 凡单次 `>= 2 MB` 的大缓冲区（如后续 SSTV 高分辨率发射原图）统一经 [large_alloc](src/platform/large_alloc.cpp) 在 WinCE 下通过 `VirtualAlloc(MEM_RESERVE, PAGE_NOACCESS)` + `MEM_COMMIT` 分配至 `0x42000000+` 共享大内存区，不侵占单进程 32 MB Slot-0 堆空间。
  - 严格控制 ARMV4I 64 KiB 线程栈，禁止在栈上放置大型工作缓冲。
- **可扩展的定点 DSP HAL 与可选加速插件架构**：
  - 主 EXE 内置通用纯定点 `ARMV4I` 基线内核（[dsp_abi.h](src/dsp_hal/dsp_abi.h)、[cpu_probe.cpp](src/dsp_hal/cpu_probe.cpp)）。
  - 面向未来 ARMv5TE/WMMX、VFPv2 或实验性 ARMv7 加速，预留纯 `extern "C"` 插件 DLL 动态加载边界与 `IsProcessorFeaturePresent` + Win32 SEH (`__try/__except`) 运行时指令探测机制。

---

## 支持模式与项目进度

- **当前状态**：已完成 **Milestone 1**（基础设施、上游源码导入、架构规范、兼容层/DSP HAL 骨架、VS2008 双平台 0 错误构建、宿主机自检与 ARM PE 合规验证）。
- **已保留的 PocketDigi 数字模式**：
  - PSK（BPSK31 / BPSK63 / BPSK125 / QPSK31 / PSK63F / PSK125F）
  - RTTY（45/50 baud）、CW、MFSK16 / MFSK8
  - Olivia、Contestia、RTTYM
  - Feld-Hell / FM-Hell、Throb / ThrobX、AX.25、RSID
- **后续路线图**：
  - **Milestone 2**：将音频层由 UI 线程 `CALLBACK_WINDOW` 重构为 `CALLBACK_EVENT` 独立高优先级线程 + 无锁 SPSC RingBuffer + 严格半双工状态机；实现纯定点 SSTV 编解码（Martin M1/M2、Scottie S1/S2、Robot 36、PD120）并在 `sstv_bench.exe` 中完成 WAV 闭环自动化回归。
  - **Milestone 3**：掌机/桌面 SSTV 图像视图 UI、基于 `third_party/stb/` + `large_alloc` 的本地图片编解码、高 DPI / 旋转适配以及可选硬件加速 DSP 插件 DLL。

---

## 构建与验证

### 环境要求

- **Visual Studio 2008 (VC++ 9.0)**（唯一权威编译器，代码严格遵循 C89 / C++98）
- **Windows Mobile 6 Professional SDK**（用于构建 `ARMV4I` 目标）
- Windows PowerShell

### 一键构建命令

```powershell
# 1. 构建 Win32 (x86) 主程序与 sstv_bench 测试靶机，并自动运行自检
.\scripts\build_x86.ps1 -Configuration Release -Action Rebuild

# 2. 构建 Windows Mobile 6 Professional SDK (ARMV4I) 主程序，并自动执行 dumpbin 合规门禁
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Rebuild
```

`build_wm_arm.ps1` 会在构建完成后自动校验生成的 `build\out\ARMV4I\<Config>\WMSSTV.exe`：
- Machine 为 `Thumb` / `ARM`（`1C2`）
- Subsystem 为 `Windows CE GUI` 且 Subsystem Version 精确为 **`5.00`**
- 静态导入表仅依赖 `commctrl.dll`、`COREDLL.dll`（严格禁止 `AYGSHELL.dll`、`IMAGING.dll`、`MSVCR90.dll`、`MFC90U.dll`）

---

## 目录结构

```text
WMSSTV/
├── AGENTS.md                   # 工程红线与 AI/开发者协作契约
├── LICENSE                     # GNU GPLv2 许可证
├── THIRD_PARTY_NOTICES.md      # 上游及第三方组件声明
├── build/vs2008/               # VS2008 解决方案与双平台工程 (.sln / .vcproj)
├── docs/                       # 架构文档、工具链探测报告与 PocketDigi 源码审计
├── scripts/                    # 自动化构建与 PE 合规校验脚本
├── src/
│   ├── common/                 # 跨 VC9/GCC 固定宽度整型与平台宏 (compat_types.h)
│   ├── platform/               # 动态 aygshell 兼容层与 >=2MB VirtualAlloc 分配器
│   ├── dsp_hal/                # 纯 C DSP 算子接口表、SEH CPU 探测与定点基线
│   ├── audio/                  # 音频收发与采样率配置
│   ├── modems/legacy/          # 移植自 PocketDigi 1.0.12 的全部经典数字模式与 DSP
│   └── ui/                     # Win32 / WinCE 界面、瀑布图与资源脚本 (含 HI_RES_AWARE)
├── tests/sstv_bench/           # Win32 x86 宿主机自检与基准测试靶机
├── third_party/                # 参考/依赖：PicoSSTV (MIT)、stb_image / stb_image_write
└── upstream/pocketdigi-1.0.12/ # 原版 PocketDigi 1.0.12 完整只读参考源码
```

---

## 文档导航

- [AGENTS.md](AGENTS.md) — 编译器、WM5/WM6/CE5 二进制兼容、内存/栈与构建纪律
- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) — 分层架构与兼容策略详解
- [docs/pocketdigi_audit.md](docs/pocketdigi_audit.md) — PocketDigi 1.0.12 源码技术审计
- [docs/toolchain_detected.md](docs/toolchain_detected.md) — 宿主机工具链与 SDK 探测记录

---

## 许可与致谢

本项目遵循 **GNU General Public License v2.0 (GPLv2)**，详见 [LICENSE](LICENSE) 与 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

致谢：
- **Vojtech Bubnik (OK1IAK)** — PocketDigi 1.0.12 原作者
- **Tomi Manninen (OH2BNS)** 及 gMFSK 贡献者
- **Jonathan Dawson (`dawsonjon`)** — PicoSSTV（MIT）定点 SSTV 算法参考
- **Sean Barrett** — `stb_image.h` / `stb_image_write.h`（MIT / Public Domain）
