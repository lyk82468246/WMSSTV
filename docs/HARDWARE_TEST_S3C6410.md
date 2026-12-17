# 真机实测报告 #2：华为 EC T820（Samsung S3C6410 / ARMv6Z ARM1176JZF-S + VFP11 / WM6.1）

本文档记录 `WMSSTV` 在第二台真实物理硬件——**华为 EC T820（Samsung S3C6410，ARMv6Z `ARM1176JZF-S` + 硬件 `VFP11`，原生横屏 WVGA `800×480` / WM6.1）** 上的全链路测试过程：包括独立 ARMv6 SIMD 插件 **`wmsstv_dsp_armv6.dll`** 的研发与实测、5 后端同场跑分、与 [Unitech PA692（TI AM3715 ARMv7 Cortex-A8）](FIRST_HARDWARE_TEST_AM3715.md) 的微架构横向对比、现场排错实录以及三组真机横屏截图验收。

---

## 1. 测试设备与软件环境档案

| 项目 | 实测读数 |
| --- | --- |
| **设备型号** | **华为 EC T820**（Huawei EC T820） |
| **处理器（SoC / 核心）** | **Samsung S3C6410**（ARMv6Z **`ARM1176JZF-S`** + 硬件流水线浮点协处理器 **`VFP11 / VFPv2`**） |
| **操作系统** | Windows Mobile 6.1 简体中文 ROM（`WinCE 5.2 Build 20782`） |
| **系统内存** | `TotalPhys = 210,220 KB`（约 205 MB），测试时 `AvailPhys ≈ 158,536 KB`，`AvailVirt = 30,016 KB` |
| **屏幕形态** | 原生横屏 **WVGA `800×480` @ `192 DPI`**（AygShell 客户区 `800×376`；CE5 CommandBar 客户区 `800×402`） |
| **OS 报告特性掩码** | `os_feat = 0x00000023`（`ARMV4I | ARMV5TE | ARMV6`；注意 OEM ROM **未报告** VFP 标志位！） |
| **Shell 动态探测** | `aygshell.dll` 动态加载成功（零静态 `aygshell.lib`），且支持 `--force-ce5-shell` 降级 `CommandBar` |
| **连接通道** | 宿主机 WMDC + 32 位 SysWOW64 PowerShell RAPI 1 |
| **验证基线提交** | `2accb85`（新增独立 `wmsstv_dsp_armv6.dll` 并全链路验证） |

---

## 2. 基础平台、内存逃逸与 CAB 真机安装验收

1. **32 MB Slot-0 逃逸验证（`large_alloc`）**：
   - 真机分配 `2 MiB` 落入 **`0x60B00000`**，`4 MiB` 落入 **`0x60D00000`**，位于 `0x42000000+` 共享大内存区，零占用 32 MB Slot-0 虚拟空间。
2. **ARM 弱内存序双线程无锁环形缓冲（`spsc_ringbuf`）**：
   - 200,000 递增样本 `98 ms` 完成，**0 错位、0 丢失**（`[PASS]`）。
3. **标准 `.CAB` 安装与升级保留验收（`scripts/test_cab_wm.ps1`）**：
   - `WMSSTV_v1.0.0_ARMV4I.cab`（`661,286 B`）通过 `\Windows\wceload.exe /silent /noui` 安装，全部 8 项文件（主程序 + 4 枚 ARM 插件 DLL + 许可文档 + 中文开始菜单快捷方式 `\Windows\“开始”菜单\程序\WMSSTV.lnk`）验证落地，保留已有 `wmsstv.ini` 与 `SavedSSTV\` 用户数据，安装态 `--smoke-tx-card BG7CAB robot36` 实测 `1,786 ms` 生成 `813,910 B` WAV（**`SMOKE_PASS`**）。

---

## 3. 真机 5 后端 DSP 同场实测成绩单（11025 Hz）

在真实 S3C6410 上对内置基线与全部 4 枚 ARM 插件 DLL 进行了 10.03 s 音频微基准与端到端 SSTV 收发同场实测：

| 后端（DLL） | 编译器与核心指令集 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX (115.2s) | PD120 RX (127.0s, 640×496) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| **Built-in Q15**（内置） | VS2008 `ARMV4I /Ot` 纯定点 C | `15 ms` | `174 ms` (`57.65×`) | `61 ms` | `6236 ms` (`18.47×`, CPU `5.4%`) | `7238 ms` (`17.55×`, CPU `5.7%`) |
| **`wmsstv_dsp_armv6.dll`** | **CeGCC ARMv6 对齐 `SMLAD` + `CLZ` + LUT FFT** | **`19 ms`** | **`75 ms` (`133.75×`, 2.32×)** | **`30 ms` (`2.03×`)** | **`5209 ms` (`22.12×`, CPU `4.5%`, `dPSNR=0.001 dB`)** | **`6135 ms` (`20.70×`, CPU `4.8%`, `dPSNR=0.000 dB`)** |
| `wmsstv_dsp_armv5te.dll` | VS2008 `armasm.exe` `SMLABB`/`SMULBB`/`QADD` | `26 ms` | `97 ms` (`103.41×`, 1.79×) | `38 ms` (`1.61×`) | `5402 ms` (`21.33×`, CPU `4.7%`, `dPSNR=0.001 dB`) | `6535 ms` (`19.44×`, CPU `5.1%`, `dPSNR=0.000 dB`) |
| `wmsstv_dsp_vfpv2.dll` | VS2008 `/QRarch5t /QRfpe-` 硬件 VFP11 | `35 ms` | `163 ms` (`61.54×`, 1.07×) | `91 ms` | —（通过 SEH 实测激活） | — |
| `wmsstv_dsp_armv7.dll` | CeGCC ARMv7 `RBIT` + `SMLAD` | — | — | — | — | **`SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截** |

> **精度结论**：`wmsstv_dsp_armv6.dll`（`22,016 B`，`5.00 Windows CE GUI`，0 外部导入，`smlad=133, clz=4, smulwb=5, rbit=0, vfp=0`）在 Martin M1 (`46.39 dB`) 与 PD120 (`33.86 dB`) 上相对基线误差仅 **`0.001 / 0.000 dB`**，比 ARMv5TE 进一步提速 **29%（解调）/ 27%（FFT）**。

---

## 4. 三大真机硬核发现与现场排坑实录

### 4.1 现场攻克 ARMv6 `CP15 A=1 / U=0` 严格对齐崩溃（`-mno-unaligned-access`）
- **现场现象**：初版 `wmsstv_dsp_armv6.dll` 在 S3C6410 上顺利通过了 `LoadLibraryW` 与 SEH 指令自测（`loaded=1, reason=OK`），但在随后执行 `sstv_fm_demod` 微基准时进程异常中止。
- **反汇编定位**：尽管手写 `SMLAD` 内联汇编已通过奇偶 tap 副本保证 100% 4-byte 对齐，但 `arm-mingw32ce-gcc -march=armv6 -O3` **默认开启了 `-munaligned-access`**，将 C 代码中的 `taps1[k + 1] = state->taps_q15[k]` 合并优化成了向奇数半字地址（`sp + 294`, `addr % 4 == 2`）写入的非对齐 32-bit `STR`（`str r2, [r1], #4`）。S3C6410 的 WM6.1 内核开启了严格对齐检查，直接触发 `EXCEPTION_DATATYPE_MISALIGNMENT`。
- **彻底修复**：在 [scripts/build_plugins_cegcc.sh](../scripts/build_plugins_cegcc.sh) 中为 ARMv6 与 ARMv7 统一加入 **`-mno-unaligned-access`**，配合 [plugins/common/dsp_smlad_core.h](../plugins/common/dsp_smlad_core.h) 的 4-byte 对齐奇偶 tap 表，彻底杜绝非对齐 32-bit 访存，复测一次全绿。

### 4.2 实证 OEM ROM 漏报 VFP 与 SEH 探针不可替代性
- S3C6410 的 WM6.1 OEM ROM 在 `IsProcessorFeaturePresent()` 中仅上报了 `os_feat = 0x00000023`（`ARMV4I | ARMV5TE | ARMV6`），**完全漏报了 `PF_ARM_VFP_SINGLE_PRECISION` / `DOUBLE_PRECISION`**。
- 得益于 `WMSSTV` 采用 Win32 SEH `__try / __except(EXCEPTION_ILLEGAL_INSTRUCTION)` 实测执行，既成功发现了隐藏的硬件 **VFP11**（`wmsstv_dsp_vfpv2.dll` 正常激活），又精准在 ARMv7 专属指令 `rbit` 上将 `wmsstv_dsp_armv7.dll` 零崩溃安全拦截。

### 4.3 双真机微架构横向对比：ARM1176 VFP11 完胜 Cortex-A8 VFP Lite，而整数 `SMLAD` 两代通杀

| 维度 | Samsung S3C6410 (`ARM1176JZF-S`, ARMv6Z) | TI AM3715 (`Cortex-A8`, ARMv7-A) |
| --- | --- | --- |
| **系统与屏幕** | WM6.1 (`Build 20782`), 横屏 `800×480` @ `192 DPI` | WM6.5 (`Build 29153`), 竖屏 `480×800` @ `192 DPI` |
| **硬件 FPU 架构** | **流水线 VFP11**（10s 解调 `163 ms`, 比 Q15 快 `1.07×`） | **非流水线 VFP Lite**（10s 解调 `474 ms`, 反慢 `2.5×`） |
| **最强插件后端** | **`wmsstv_dsp_armv6.dll`**（10s 解调 `75 ms`, `2.32×`） | **`wmsstv_dsp_armv7.dll`**（10s 解调 `37 ms`, `5.19×`） |
| **Martin M1 实测 CPU** | **`4.5%`**（`22.12×` 实时） | **`3.6%`**（`27.6×` 实时） |

> **架构选型结论**：保持 `armv5te`、`armv6`、`vfpv2`、`armv7` 四枚插件 **正交独立、零跨 DLL 依赖**（通过源码头 [dsp_smlad_core.h](../plugins/common/dsp_smlad_core.h) 复用），运行时进程内最多仅加载 **1 枚** 最优 DLL，既严守 WinCE 32 MB Slot-0 预算，又为未来面向 Cortex-A8 / QSD8250 单独演进 ARMv7 / NEON 留足空间。

---

## 5. S3C6410 真机实况与横屏 GUI 截图验收

### 5.1 真实空口麦克风接收实况（原生横屏 WM6.1 `800×480` @ `192 DPI`，Robot 36）
真机直接通过内置麦克风声学接收解码完成的 `240/240` 行 Robot 36 实况全屏截图（完整含 WM6.1 顶部任务栏与底部 AygShell 菜单栏、右侧实时瀑布图与 1.2/1.5/1.9/2.3 kHz 标尺，自动斜率补偿实测 `1334 ppm` 拉直全图，底部按钮零遮挡）：

![S3C6410 真机实况接收 Robot 36 800x480](assets/s3c6410_hardware_test/s3c6410_live_rx_800x480.png)

### 5.2 纯 CE5 降级模式（`--force-ce5-shell`，`800×402`）
不加载 `aygshell.dll`，自动切换至顶部 `CommandBar`（`工具 / 通道 / 调制 / 宏 / CAT`）与横屏左右分栏视图：

![S3C6410 纯 CE5 降级 800x402](assets/s3c6410_hardware_test/s3c6410_ce5_fallback_800x402.png)

### 5.3 模拟 CE5 导航仪小横屏（`480×272` @ `192 DPI`）
紧凑按钮高度压缩生效，左侧图像与右侧瀑布图/按键/状态行均清晰可见：

![S3C6410 模拟 480x272 横屏](assets/s3c6410_hardware_test/s3c6410_ce5_480x272.png)
