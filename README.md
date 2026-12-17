# WMSSTV — 面向 Windows Mobile / WinCE 的全能数字模式与 SSTV 电台软件

[English](README.en.md) | **简体中文**

**WMSSTV** 是一款面向复古掌机（**Windows Mobile 6.x / Windows Mobile 5.0 / Windows CE 5.0，ARMV4I**）及 **Win32 (x86)** 桌面的开源业余无线电全能数字模式与 **SSTV（慢扫描电视）** 收发软件（GPLv2），基于 **PocketDigi 1.0.12** 现代化模块化重构而来。

---

## 核心特性

- **10 种主流 SSTV 纯定点内核（默认 11025 Hz，兼顾老机性能与高精度）**：
  - **Martin**：`M1` (VIS 44)、`M2` (VIS 40) — `320×256`
  - **Scottie**：`S1` (VIS 60)、`S2` (VIS 56) — `320×256`
  - **Robot**：`Robot 36` (VIS 8)、`Robot 72` (VIS 12) — `320×240`
  - **PD（含 ISS 空间站主力 PD120）**：`PD50` (VIS 93)、`PD90` (VIS 99)、`PD120` (VIS 95, `640×496`)、`PD180` (VIS 96, `640×496`)
  - 自动 VIS 识别 + 手动强制模式、盲信噪比自适应 LPF、飞轮抗丢行同步，以及 **±1.0% (±10,000 ppm) 自动斜率校正**（实测残余偏移 `< 0.25 px`）。
- **完整保留 PocketDigi 全部传统电传模式**：
  - PSK31/63/125、QPSK31、RTTY、CW、MFSK16/8、Olivia、Contestia、RTTYM、Feld-Hell/FM-Hell、Throb/ThrobX、AX.25、RSID，支持菜单一键在 **SSTV ↔ Digi Modes** 间热切（严格半双工独占声卡互斥）。
- **独立实时音频引擎 + 32 MB Slot-0 内存安全 + 便携 INI 配置**：
  - `CALLBACK_EVENT` 独立高优先级音频线程 + 无锁 SPSC RingBuffer；防休眠电源锁（`SystemIdleTimerReset` + 动态 `BKL1:` 背光保持）。
  - 集成 `stb_image` / `stb_image_write` 并路由至 [large_alloc](src/platform/large_alloc.cpp)（`>= 2 MB` 落入 WinCE `0x42000000+` 大内存共享区，缩放后立即释放），自带 QSL 测试卡、8×8 点阵呼号水印与 `<exe_dir>\SavedSSTV\` PNG 自动保存；绿色便携 `<exe_dir>\wmsstv.ini`（兼容冷重启清空注册表的 CE5 设备）。
- **高 DPI 竖屏 / 横屏 (`480×272`) / 纯 CE5 自适应界面与可扩展多语言（i18n）**：
  - 实时 `800–2600 Hz` 瀑布图叠加 `1200 / 1500 / 1900 / 2300 Hz` 彩色频率标尺与 Peak/CLIP 电平条；横屏自动切换左右分栏（左 60% 全高画布 + 右侧瀑布图与双排触控键）；纯 CE5 无 `aygshell.dll` 时自动降级标准 `CommandBar`。
  - 内置 **简体中文 (`zh-CN`)** 与 **英文 (`en-US`)** UTF-8 语言包（以 `RCDATA` 嵌入单文件 EXE，零外部依赖），启动按系统 `LANGID` 自动匹配并支持在 `工具 → 语言 / Language` 菜单内**实时热切换**（写入 `wmsstv.ini`）；后续拓展新语言无需重编译，只需参考 [en-US.lang](resources/lang/en-US.lang) 将新的 UTF-8 `.lang` 文件放入 `<exe_dir>\lang\` 即可自动发现与回退加载。
- **可选 SEH 安全加速插件 DLL（零强依赖，仅导入 `COREDLL.dll`）**：
  - `wmsstv_dsp_armv5te.dll`（7.5 KB，VS2008 `armasm.exe` `SMULBB`/`SMLABB`/`SMULWB`/`QADD`）
  - `wmsstv_dsp_vfpv2.dll`（12 KB，VS2008 KB947894 `/QRfpe-`，严格 `d0-d15`）
  - `wmsstv_dsp_armv7.dll`（12.5 KB，CeGCC ARMv7 `SMLAD` 双通道 16-bit SIMD + 无分支 `CLZ` CORDIC + `RBIT` FFT，零外部导入，无需 `LoadModuleLow` 直跑 WM6.1/6.5）
  - 内置 `Tools → DSP Acceleration...` 后端切换与一键 A/B 跑分对比页；不支持硬件指令时通过 Win32 SEH 零崩溃拦截并安全回退内置纯定点基线。

---

## 平台兼容矩阵

| 目标平台 | 架构 / 子系统 | Shell 兼容 | 推荐后端 |
| :--- | :--- | :--- | :--- |
| **Windows Mobile 6.0 / 6.1 / 6.5 (Pro / Standard)** | `ARMV4I` (`/SUBSYSTEM:WINDOWSCE,5.00`) | 动态 `aygshell.dll` + `HI_RES_AWARE` | `Auto`（ARMv7 / VFPv2 / ARMv5TE / Fixed Q15） |
| **Windows Mobile 5.0 (Pocket PC & Standard 智能手机)** | 同单一 `ARMV4I` EXE | 动态 `aygshell.dll` + 131 DPI 双排按键 + 内置选图器 | `Auto`（ARMv5TE / Fixed Q15） |
| **Windows CE 5.0**（含 480×272 导航仪） | 同单一 `ARMV4I` EXE | 无 `aygshell.dll` 自动降级 `CommandBar` | `Auto`（ARMv5TE / Fixed Q15） |
| **Win32 Desktop (x86)** | `x86` (`/MT`) | 原生桌面窗口 | `Auto`（`wmsstv_dsp_x86_fp.dll` / Fixed Q15） |

---

## 电台连接简明指南

1. **声学耦合（零线材最快上手）**：掌机扬声器/麦克风直接靠近手台/电台；发射时可先用 `SSTV → Load Test Card` + `Callsign & Overlay...` 打上呼号。
2. **有线音频 + VOX**：通过 2.5mm/3.5mm/ExtUSB 隔离音频线接入电台 Data/Mic/Spk 口，开启电台 VOX 即可自动触发发射；注意观察瀑布图右侧 Peak 条避免触发红色 `CLIP`。
3. **串口 / 蓝牙串口 PTT**：在 `Tools → Setup → TRX Control` 配置 COM 口及 RTS/DTR 脚位，SSTV 与 Digi 模式共用同一套 PTT 控制。
4. **离线录音解码**：菜单 `SSTV → Decode WAV File...` 支持直接解码 16-bit 单声道 PCM WAV 录音并保存 PNG。

---

## 从源码构建、测试与打包

环境要求：**Visual Studio 2008 (VC++ 9.0)** + **Windows Mobile 6 Professional SDK** +（可选）WSL2 CeGCC (`/opt/cegcc/bin/arm-mingw32ce-gcc`)。

```powershell
# 1. 编译 Win32 (x86) + 插件，运行全套双后端 10+20 模式与 INI/内存回归测试
.\scripts\build_x86.ps1 -Configuration Release -Action Build

# 2. 编译 WM6 ARMV4I 主程序 + arm_bench + ARMv5TE/VFPv2 插件，并执行 dumpbin 合规门禁
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Build

# 3. （可选，WSL2）编译 CeGCC ARMv7 VFPv3-D16 插件
wsl -e sh scripts/build_plugins_cegcc.sh

# 4. 生成标准微软 .CAB 安装包、绿色便携 .ZIP 与 SHA256SUMS.txt（输出至 build\release\）
.\scripts\build_release.ps1 -Version v1.0.0

# 5. 连接 WM6 模拟器 / 真机 (RAPI 1) 执行自动化验证：
.\scripts\run_arm_bench.ps1     # 实机性能基准 + 三插件 SEH 拦截验证
.\scripts\run_wm_smoke.ps1      # WMSSTV.exe 端到端 WAV 解码/发射冒烟
.\scripts\run_wm_gui_gate.ps1   # 竖屏 / 480x272 横屏 / 纯 CE5 实窗截屏验收
.\scripts\test_cab_wm.ps1       # wceload.exe 真实 CAB 安装与启动冒烟
```

---

## 实测性能参考

- **Win32 (x86) 宿主机**：Martin M1 (115.35 s @ 11025 Hz) 内置定点 `170.5×` 实时，`wmsstv_dsp_x86_fp.dll` 浮点核可达 **`850×–1122×` 实时**。
- **WM6 Professional ARMV4I 模拟器 (`CE 5.2.318`)**：纯定点基线端到端 RX 达 **32×–38× 实时**（含 640×496 ISS PD120），`LargeAlloc` 实测落入 `0x52200000` 共享大内存区；三枚硬件加速插件在 ARM920T 模拟器上均被 Win32 SEH 零崩溃精准拦截。

---

## 文档导航与开源许可

本仓库不仅提供源码，也系统沉淀了复古 Windows Mobile / WinCE 原生开发、多 ISA 插件与自动化验证的完整工程参考文档（欢迎其他 WM/CE 项目直接借鉴）：

| 文档 | 内容摘要 |
| --- | --- |
| [docs/README.md](docs/README.md) | 文档总索引与维护规范 |
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | 分层架构、三线程模型、半双工声卡状态机与 32 MB Slot-0 内存契约 |
| [docs/WM_CE_PLATFORM_GUIDE.md](docs/WM_CE_PLATFORM_GUIDE.md) | **WM6 Pro / WM5 Standard / 纯 CE5 通用开发实战手册**（131 DPI、无 `commdlg.dll` 选图器、原子 INI、无 `CP_UTF8` i18n、电源锁与生命周期） |
| [docs/DSP_AND_PLUGINS.md](docs/DSP_AND_PLUGINS.md) | 无锁音频引擎、10 模式纯定点 SSTV 算法、MSVC + CeGCC 插件 ABI v3、KB947894 `/QRfpe-` 与 SEH 探针 |
| [docs/BUILDING.md](docs/BUILDING.md) | VS2008 + WM6 SDK + WSL2 CeGCC 编译、`.res` 刷新、`dumpbin` 门禁与 `cabwiz.exe` 打包 |
| [docs/TESTING.md](docs/TESTING.md) | 静态审计、宿主机双后端 10+20 回归实验室、32 位 RAPI 1 设备/模拟器门禁与 CLI 参数 |
| [docs/FIRST_HARDWARE_TEST_AM3715.md](docs/FIRST_HARDWARE_TEST_AM3715.md) | **首次真实 ARMv7 硬件实测报告（Unitech PA692 / TI AM3715 / WM6.5，含四后端数据、CeGCC 193 排坑与实机截图）** |
| [docs/HARDWARE_TEST_S3C6410.md](docs/HARDWARE_TEST_S3C6410.md) | **真实 ARMv6Z 硬件实测报告（华为 EC T820 / Samsung S3C6410 / WM6.1，含 5 后端数据、`-mno-unaligned-access` 排坑与横屏实机截图）** |
| [docs/HARDWARE_TEST_OPTICON_H21.md](docs/HARDWARE_TEST_OPTICON_H21.md) | **真实 ARMv6 无 VFP 硬件实测报告（Opticon H-21 / Qualcomm MSM7225 / 英文 WM6.5 VGA，含 SEH 双拦截与三机对比）** |
| [docs/HARDWARE_TEST_HUAWEI_C8300.md](docs/HARDWARE_TEST_HUAWEI_C8300.md) | **真实 ARMv5TEJ 硬件实测报告（华为 C8300 / 海思 K3 / WM6.5.3 HVGA，含 SEH 三连拦截、ARMv5TE 汇编主场与四机全栈矩阵）** |
| [docs/TROUBLESHOOTING.md](docs/TROUBLESHOOTING.md) | 编译、DLL 缓存、Smart Minimize、WM5 Standard、WMDC/RAPI 与电台音频排坑手册 |
| [docs/I18N_GUIDE.md](docs/I18N_GUIDE.md) | 零重编译新增外部 `.lang` 语言包指南 |
| [AGENTS.md](AGENTS.md) | 硬性工程契约（VC++ 9.0 / C++98 / 5.00 / Slot-0 / 64 KiB 栈 / VFP `d0-d15`） |
| [docs/pocketdigi_audit.md](docs/pocketdigi_audit.md) / [docs/toolchain_detected.md](docs/toolchain_detected.md) / [docs/RELEASE_NOTES_v1.0.md](docs/RELEASE_NOTES_v1.0.md) | 上游 PocketDigi 审计、工具链探测与发布说明草稿 |

- 开源协议：**GNU GPLv2**（详见 [LICENSE](LICENSE) 与 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)）。致谢 Vojtech Bubnik (OK1IAK)、Tomi Manninen (OH2BNS)、Jonathan Dawson (PicoSSTV) 与 Sean Barrett (`stb`)。
