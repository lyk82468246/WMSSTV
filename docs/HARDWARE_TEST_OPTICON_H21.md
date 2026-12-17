# 真机实测报告 #3：Opticon H-21（Qualcomm MSM7225 ARMv6 无 VFP / 英文 WM6.5 VGA）

本文档记录 `WMSSTV` 在第三台真实物理硬件——**Opticon H-21（工业三防终端，Qualcomm MSM7225 `ARM1136EJ-S @ 528 MHz`、无硬件 VFP、VGA `480×640` / 英文 WM 6.5）** 上的全链路测试过程、SEH 双重拦截验证、5 后端跑分数据、三台物理设备横向对比以及英文界面 VGA 实窗截图验收。

---

## 1. 测试设备与软件环境档案

| 项目 | 实测读数 |
| --- | --- |
| **设备型号** | **Opticon H-21**（工业级 IP64 三防手持终端） |
| **处理器（SoC / 核心）** | **Qualcomm MSM7225** @ `528 MHz`（**`ARM1136EJ-S`**，ARMv6 架构，**无硬件 VFP 浮点单元**） |
| **操作系统** | Windows Mobile 6.5 英文 ROM（`WinCE 5.2 Build 21857`，`i18n` 自动检测切换至 `en-US`） |
| **系统内存** | `TotalPhys = 156,232 KB`（可用 RAM 约 152 MB，测试时 `AvailPhys = 93,180 KB`），`AvailVirt = 28,928 KB` |
| **屏幕与 DPI** | 2.8" **VGA `480×640` @ `192 DPI`**（AygShell 客户区 `480×536`；CE5 CommandBar 客户区 `480×562`） |
| **OS 报告特性掩码** | `os_feat = 0x00000023`（`ARMV4I | ARMV5TE | ARMV6`） |
| **Shell 动态探测** | `aygshell.dll` 动态加载成功（零静态 `aygshell.lib`），且支持 `--force-ce5-shell` 降级 `CommandBar` |
| **验证基线** | `nightly (2026.12.13.01)` / `6ef6871` |

---

## 2. 基础平台、内存逃逸与 CAB 真机安装验收

1. **32 MB Slot-0 逃逸验证（`large_alloc`）**：
   - 真机分配 `2 MiB` 落入 **`0x5A400000`**，`4 MiB` 落入 **`0x5A600000`**，完全位于 `0x42000000+` 共享大内存区，零占用 32 MB Slot-0 虚拟空间。
2. **ARM 弱内存序双线程无锁环形缓冲（`spsc_ringbuf`）**：
   - 200,000 递增样本 `99 ms` 完成，**0 错位、0 丢失**（`[PASS]`）。
3. **标准 `.CAB` 安装与升级保留验收（`scripts/test_cab_wm.ps1`）**：
   - `wmsstv-nightly-armv4i.cab`（`661,286 B`）通过 `\Windows\wceload.exe /silent /noui` 安装，全部 8 项文件（主程序 + 4 枚 ARM 插件 DLL + 许可文档 + 英文开始菜单快捷方式 `\Windows\Start Menu\Programs\WMSSTV.lnk`）验证落地，升级保留用户 `wmsstv.ini` 与 `SavedSSTV\`，安装态 `--smoke-tx-card BG7CAB robot36` 实测 `2,239 ms` 生成 `813,910 B` WAV（**`SMOKE_PASS`**）。
   - *注*：Opticon H-21 工业 ROM 默认开启未签名程序执行确认策略（RAPI 静默启动未签名 EXE 返回错误码 `30123`）；在设备端正常确认或按开发机流程配置后即可流畅运行。

---

## 3. 真机 5 后端 DSP 同场实测成绩单（11025 Hz）

在真实 Opticon H-21（MSM7225）上同场实测内置基线与全部 4 枚 ARM 插件 DLL：

| 后端（DLL） | 编译器与核心指令集 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX (115.2s) | PD120 RX (127.0s, 640×496) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| **Built-in Q15**（内置） | VS2008 `ARMV4I /Ot` 纯定点 C | `21 ms` | `230 ms` (`43.61×`) | `76 ms` | `8012 ms` (`14.38×`, CPU `7.0%`) | `9395 ms` (`13.52×`, CPU `7.4%`) |
| **`wmsstv_dsp_armv6.dll`** | **CeGCC ARMv6 对齐 `SMLAD` + `CLZ` + LUT FFT** | **`32 ms`** | **`99 ms` (`101.32×`, 2.32×)** | **`37 ms` (`2.05×`)** | **`6487 ms` (`17.76×`, CPU `5.6%`, `dPSNR=0.001 dB`)** | **`7665 ms` (`16.57×`, CPU `6.0%`, `dPSNR=0.000 dB`)** |
| `wmsstv_dsp_armv5te.dll` | VS2008 `armasm.exe` `SMLABB`/`SMULBB`/`QADD` | `34 ms` | `131 ms` (`76.57×`, 1.76×) | `53 ms` (`1.43×`) | `6886 ms` (`16.73×`, CPU `6.0%`, `dPSNR=0.001 dB`) | `8101 ms` (`15.68×`, CPU `6.4%`, `dPSNR=0.000 dB`) |
| `wmsstv_dsp_vfpv2.dll` | VS2008 `/QRarch5t /QRfpe-` VFPv2 | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |
| `wmsstv_dsp_armv7.dll` | CeGCC ARMv7 `RBIT` + `SMLAD` | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |

---

## 4. 三台真实物理设备终极横向对比

至此 `WMSSTV` 已覆盖 **ARMv7（带 VFP Lite）**、**ARMv6Z（带 VFP11）** 与 **ARMv6（无 VFP）** 三大经典 Windows Mobile 芯片族群，同时覆盖中文 / 英文 ROM 与竖屏 WVGA / 横屏 WVGA / 竖屏 VGA 三类高 DPI 屏幕：

| 对比维度 | Unitech PA692 / TI AM3715 ([报告 #1](FIRST_HARDWARE_TEST_AM3715.md)) | 华为 EC T820 / Samsung S3C6410 ([报告 #2](HARDWARE_TEST_S3C6410.md)) | Opticon H-21 / Qualcomm MSM7225（本文） |
| --- | --- | --- | --- |
| **CPU 核心 / ISA** | `Cortex-A8`（ARMv7-A） | `ARM1176JZF-S`（ARMv6Z） | `ARM1136EJ-S @ 528 MHz`（ARMv6） |
| **硬件 FPU** | VFP Lite（非流水线） | VFP11（流水线，OEM 漏报、SEH 发现） | **无硬件 VFP**（SEH 精准拦截） |
| **OS 与屏幕形态** | 中文 WM6.5，竖屏 WVGA `480×800` @ 192 DPI | 中文 WM6.1，横屏 WVGA `800×480` @ 192 DPI | **英文 WM6.5，竖屏 VGA `480×640` @ 192 DPI** |
| **Auto 命中最佳插件** | **`wmsstv_dsp_armv7.dll`** | **`wmsstv_dsp_armv6.dll`** | **`wmsstv_dsp_armv6.dll`** |
| **10s 解调（基线 → 最优）** | `192 ms → 37 ms` (**`5.19×`**, `271× RTF`) | `174 ms → 75 ms` (**`2.32×`**, `134× RTF`) | `230 ms → 99 ms` (**`2.32×`**, `101× RTF`) |
| **10s FFT256（基线 → 最优）** | `28 ms → 13 ms` (**`2.15×`**) | `61 ms → 30 ms` (**`2.03×`**) | `76 ms → 37 ms` (**`2.05×`**) |
| **Martin M1 RX 实测 CPU** | `3.6%` (`27.6×` 实时) | `4.5%` (`22.1×` 实时) | **`5.6%`** (`17.8×` 实时) |
| **PD120 (`640×496`) 实测 CPU** | `4.4%` (`22.6×` 实时) | `4.8%` (`20.7×` 实时) | **`6.0%`** (`16.6×` 实时) |

> **关键结论**：即使在 528 MHz、无硬件浮点单元的早期高通 MSM7225 工业机上，独立 ARMv6 `SMLAD` 插件也能把 SSTV 实时解调稳定推到 **101× 实时（解调加速 `2.32×`、FFT 加速 `2.05×`，较 ARMv5TE 再快 32% / 43%）**，高清 ISS `PD120 (640×496)` 接收 CPU 占用仅 **6.0%**。
>
> **现场触摸排坑记录（`f8eb94e`）**：在 H-21（WM 6.5.0 `Build 21857` + 2.8" `~286 PPI` 电阻屏）实测中发现，自绘画布此前仅监听 `WM_LBUTTONUP` 而未消费 `WM_LBUTTONDOWN` 时会被早期 WM 6.5.0 `TouchGWES` 手势层吞掉点击（在 WM 6.1 与 WM 6.5.3 上不易触发）；改为在 `WM_LBUTTONDOWN` 直接消费并返回 `0` 后在 H-21 上复测一点即切、100% 稳定。

---

## 5. Opticon H-21 英文版 VGA 真机实窗截图验收（`scripts/run_wm_gui_gate.ps1`）

全部三组真机截图一次通过自动分辨率与像素分布门禁（`ALL GUI SCREENSHOT GATES PASSED`），且自动跟随英文 ROM 呈现 `en-US` 界面：

### 5.1 竖屏 VGA WM6.5 AygShell（`480×536` @ `192 DPI`，Robot 36 解码完成）
顶部频率标尺瀑布图、居中 4:3 画布、状态行与底部两排触控按键清晰对齐，零遮挡：

![Opticon H-21 VGA 竖屏 480x536](assets/opticon_h21_hardware_test/h21_vga_portrait_480x536.png)

### 5.2 纯 CE5 降级模式（`--force-ce5-shell`，`480×562`）
不加载 `aygshell.dll`，自动切换至顶部英文 `CommandBar`（`Tools / Chnls / Modem / Macro / CAT`）与完整竖屏布局：

![Opticon H-21 纯 CE5 降级 480x562](assets/opticon_h21_hardware_test/h21_ce5_fallback_480x562.png)

### 5.3 模拟 CE5 导航仪小横屏（`480×272` @ `192 DPI`）
紧凑横屏左右分栏布局在 192 DPI 英文界面下清晰无裁切：

![Opticon H-21 模拟 480x272 横屏](assets/opticon_h21_hardware_test/h21_ce5_480x272.png)
