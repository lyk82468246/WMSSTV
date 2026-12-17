# 真机实测报告 #4：华为 C8300（海思 K3 / ARMv5TEJ 无 VFP / WM6.5.3 HVGA）

本文档记录 `WMSSTV` 在第四台真实物理硬件——**华为 C8300（海思半导体早期 K3V1 / Hi3611 `ARM926EJ-S` ARMv5TEJ、无硬件 VFP、HVGA `320×480` / 中文 WM 6.5.3）** 上的全链路验收：包括 **VFPv2 / ARMv7 / ARMv6 三重 SEH 零崩溃安全拦截**、手写汇编 **`wmsstv_dsp_armv5te.dll`** 主场性能验证、四台物理设备全栈对比矩阵，以及 HVGA 实窗截图与 CAB 安装实测。

---

## 1. 测试设备与软件环境档案

| 项目 | 实测读数 |
| --- | --- |
| **设备型号** | **华为 C8300**（Huawei C8300，中国电信 EVDO/GSM 双模智能机） |
| **处理器（SoC / 核心）** | **海思 K3 / Hi3611**（**`ARM926EJ-S`**，ARMv5TEJ 架构，无硬件 VFP，16 KB I/D-Cache） |
| **操作系统** | Windows Mobile 6.5.3 简体中文 ROM（`WinCE 5.2 Build 23121`，`i18n` 自动切换 `zh-CN`） |
| **系统内存** | `TotalPhys = 209,456 KB`（约 205 MB，测试时 `AvailPhys = 159,772 KB`），`AvailVirt = 29,440 KB` |
| **屏幕形态** | 3.2" **HVGA `320×480`**（AygShell 客户区 `320×410`；CE5 CommandBar 客户区 `320×429`） |
| **OS 报告特性掩码** | `os_feat = 0x00000003`（`ARMV4I | ARMV5TE`） |
| **Shell 动态探测** | `aygshell.dll` 动态加载成功（零静态 `aygshell.lib`），且支持 `--force-ce5-shell` 降级 `CommandBar` |
| **验证基线** | `nightly (2026.12.17.01)` / `a4437ae` |

---

## 2. 基础平台、内存逃逸与 CAB 真机安装验收

1. **32 MB Slot-0 逃逸验证（`large_alloc`）**：
   - 真机分配 `2 MiB` 落入 **`0x5CD00000`**，`4 MiB` 落入 **`0x5CF00000`**，完全位于 `0x42000000+` 共享大内存区，零占用 32 MB Slot-0 虚拟空间。
2. **ARM 弱内存序双线程无锁环形缓冲（`spsc_ringbuf`）**：
   - 200,000 递增样本 `130 ms` 完成，**0 错位、0 丢失**（`[PASS]`）。
3. **标准 `.CAB` 安装与升级保留验收（`scripts/test_cab_wm.ps1`）**：
   - `wmsstv-nightly-armv4i.cab`（`661,286 B`）通过 `\Windows\wceload.exe /silent /noui` 安装，全部 8 项文件及中文开始菜单快捷方式 `\Windows\“开始”菜单\程序\WMSSTV.lnk` 全部验证落地，保留用户 `wmsstv.ini` 与 `SavedSSTV\`；安装态 `--smoke-tx-card BG7CAB robot36` 实测 `1,755 ms` 生成 `813,910 B` WAV（**`SMOKE_PASS`**）。
   - *注*：早期海思 K3 USB RNDIS / ActiveSync 驱动在连续高频 RAPI 轮询后偶发 RAPI RPC 管道假死（`CeCreateFile` 阻塞后报 `err=0`），拔插一次 USB 数据线即可立刻恢复。

---

## 3. 真机 5 后端 DSP 同场实测成绩单（11025 Hz）

| 后端（DLL） | 编译器与核心指令集 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX (115.2s) | PD120 RX (127.0s, 640×496) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| **Built-in Q15**（内置） | VS2008 `ARMV4I /Ot` 纯定点 C | `22 ms` | `290 ms` (`34.59×`) | `104 ms` | `9730 ms` (`11.84×`, CPU `8.4%`) | `11304 ms` (`11.24×`, CPU `8.9%`) |
| **`wmsstv_dsp_armv5te.dll`** | **VS2008 `armasm.exe` `SMLABB`/`SMULBB`/`QADD`** | **`42 ms`** | **`155 ms` (`64.72×`, 1.87×)** | **`62 ms` (`1.68×`)** | **`8278 ms` (`13.92×`, CPU `7.2%`, `dPSNR=0.001 dB`)** | **`9687 ms` (`13.11×`, CPU `7.6%`, `dPSNR=0.000 dB`)** |
| `wmsstv_dsp_armv6.dll` | CeGCC ARMv6 `SMLAD` + `CLZ` | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |
| `wmsstv_dsp_vfpv2.dll` | VS2008 `/QRarch5t /QRfpe-` VFPv2 | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |
| `wmsstv_dsp_armv7.dll` | CeGCC ARMv7 `RBIT` + `SMLAD` | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |

---

## 4. 四台真实物理设备终极全栈对比矩阵

至此 `WMSSTV` 在真实物理设备上的实测矩阵已完整横跨 **ARMv5TEJ → ARMv6 (无 VFP) → ARMv6Z (+VFP11) → ARMv7 (+VFP Lite)** 四代核心、**WM 6.1 / 6.5.0 / 6.5.3** 三个系统分支、**中文 / 英文** 双语 ROM 以及 **HVGA / VGA / 竖屏 WVGA / 横屏 WVGA** 四种屏幕形态：

| 对比维度 | Unitech PA692 ([报告 #1](FIRST_HARDWARE_TEST_AM3715.md)) | 华为 EC T820 ([报告 #2](HARDWARE_TEST_S3C6410.md)) | Opticon H-21 ([报告 #3](HARDWARE_TEST_OPTICON_H21.md)) | 华为 C8300（本文） |
| --- | --- | --- | --- | --- |
| **SoC / 核心** | TI AM3715 (`Cortex-A8`, ARMv7-A) | Samsung S3C6410 (`ARM1176JZF-S`, ARMv6Z) | Qualcomm MSM7225 (`ARM1136EJ-S`, ARMv6) | **海思 K3 / Hi3611 (`ARM926EJ-S`, ARMv5TEJ)** |
| **硬件 FPU** | VFP Lite（非流水线） | VFP11（流水线，SEH 发现） | 无硬件 VFP（SEH 拦截） | **无硬件 VFP（SEH 拦截）** |
| **系统与屏幕** | 中文 WM6.5.3，竖屏 WVGA `480×800` | 中文 WM6.1，横屏 WVGA `800×480` | 英文 WM6.5.0，竖屏 VGA `480×640` | **中文 WM6.5.3，竖屏 HVGA `320×480`** |
| **SEH 拦截插件** | 无 | `armv7` | `vfpv2` + `armv7` | **`vfpv2` + `armv7` + `armv6`（三连拦截）** |
| **Auto 最佳插件** | **`wmsstv_dsp_armv7.dll`** | **`wmsstv_dsp_armv6.dll`** | **`wmsstv_dsp_armv6.dll`** | **`wmsstv_dsp_armv5te.dll`** |
| **10s 解调（基线 → 最优）** | `192 → 37 ms` (**`5.19×`**, `271× RTF`) | `174 → 75 ms` (**`2.32×`**, `134× RTF`) | `230 → 99 ms` (**`2.32×`**, `101× RTF`) | `290 → 155 ms` (**`1.87×`**, `65× RTF`) |
| **10s FFT256** | `28 → 13 ms` (`2.15×`) | `61 → 30 ms` (`2.03×`) | `76 → 37 ms` (`2.05×`) | `104 → 62 ms` (`1.68×`) |
| **Martin M1 RX CPU** | `3.6%` (`27.6×` 实时) | `4.5%` (`22.1×` 实时) | `5.6%` (`17.8×` 实时) | **`7.2%` (`13.9×` 实时)** |
| **PD120 (`640×496`) CPU** | `4.4%` (`22.6×` 实时) | `4.8%` (`20.7×` 实时) | `6.0%` (`16.6×` 实时) | **`7.6%` (`13.1×` 实时)** |

---

## 5. 华为 C8300 HVGA 真机实窗截图验收（`scripts/run_wm_gui_gate.ps1`）

全部三组真机截图一次通过像素与分辨率门禁（`ALL GUI SCREENSHOT GATES PASSED`）：

### 5.1 竖屏 HVGA WM6.5.3 AygShell（`320×410`，Robot 36 解码完成）
`320×240` Robot 36 图像在 `320px` 宽 HVGA 屏上近乎 1:1 满宽铺满，顶部 1.2/1.5/1.9/2.3 kHz 瀑布图与底部双排触控按键、状态行清晰无裁切：

![华为 C8300 HVGA 竖屏 320x410](assets/huawei_c8300_hardware_test/c8300_hvga_portrait_320x410.png)

### 5.2 纯 CE5 降级模式（`--force-ce5-shell`，`320×429`）
不加载 `aygshell.dll`，自动切换至顶部 `CommandBar`（`工具 / 通道 / 调制 / 宏 / CAT`）与完整竖屏布局：

![华为 C8300 纯 CE5 降级 320x429](assets/huawei_c8300_hardware_test/c8300_ce5_fallback_320x429.png)

### 5.3 模拟 CE5 导航仪小横屏（`480×272`）
左右分栏横屏布局在 HVGA DPI 下非常宽松优雅，双行状态文字完整显示：

![华为 C8300 模拟 480x272 横屏](assets/huawei_c8300_hardware_test/c8300_ce5_480x272.png)
