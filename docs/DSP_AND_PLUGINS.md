# 实时音频引擎、纯定点 SSTV 内核与多 ISA 加速插件规范

本文档面向希望了解或复用 `WMSSTV` 实时音频架构、纯定点 SSTV 调制解调算法，以及在 Windows Mobile / WinCE 上构建 **MSVC + CeGCC 跨编译器多 ISA / VFP 硬件加速插件 DLL** 的开发者。

---

## 1. 实时无锁音频引擎（`src/audio/`）

### 1.1 为什么弃用 `CALLBACK_WINDOW`
原版 PocketDigi 使用 `waveInOpen(..., CALLBACK_WINDOW)` 在主 UI 窗口消息循环里回调处理音频，一旦拖拽菜单、重绘 GDI 或触发低速闪存 I/O 就会立即丢帧断音。`WMSSTV` 的新音频引擎（[audio_engine.h](../src/audio/audio_engine.h)）彻底改用：
- **`CALLBACK_EVENT` + 独立高优先级 I/O 线程（`THREAD_PRIORITY_ABOVE_NORMAL`）**：循环挂入 6–8 块 `WAVEHDR`，等待驱动触发事件后仅在 `WAVEHDR` 与无锁环形缓冲间做 `memcpy`，**零 DSP、零堆分配、零 UI/GDI 调用**。
- **无锁 SPSC RingBuffer（[spsc_ringbuf.h](../src/audio/spsc_ringbuf.h)）**：严格 VC++ 9.0 C++98 实现（不依赖 `<atomic>`），容量为 2 的幂（`int16_t` 样本），读写指针通过 Win32/WinCE `Interlocked*` / 内存屏障保证 ARM 弱内存序下的可见性，单线程生产、单线程消费无锁免阻塞。
- **支持采样率**：`8000` / `11025`（SSTV 推荐默认）/ `16000` / `22050 Hz`，16-bit Mono PCM，自动计算 `nBlockAlign = 2` 与 `nAvgBytesPerSec = sample_rate * 2`（并顺手修复了原版 `sndmodem.c` 遗留的 `nAvgBytesPerSec` 及 `waveOutGetNumDevs()` Bug）。
- **实时遥测**：I/O 线程轻量维护 Peak 峰值电平、红色 `CLIP` 削波标志与 RX Overrun / TX Underrun 丢帧计数。

---

## 2. 纯定点 SSTV 收发内核（`src/modems/sstv/`）

内核完全以采样率参数化（默认 `11025 Hz`，同时支持 `16000 Hz`），所有核心运算基于 16/32/64 位整数与 Q15 定点，在无 FPU 的 ARM920T / PXA270 掌机上也能跑到 **30× 以上实时倍率**。

### 2.1 支持的 10 种标准模式（`sstv_modes.cpp`）

| 模式 | VIS 码 | 分辨率 | 色彩编码 | 同步脉宽 | 备注 |
| --- | --- | --- | --- | --- | --- |
| **Martin M1** | `44` | `320×256` | G-B-R 逐行 | `4.862 ms` | 欧洲/短波最常用（约 115 s） |
| **Martin M2** | `40` | `320×256` | G-B-R 逐行 | `4.862 ms` | 快速版（约 58 s） |
| **Scottie S1** | `60` | `320×256` | G-B-Sync-R | `9.000 ms` | 北美常用；首行含 9 ms 前置同步 |
| **Scottie S2** | `56` | `320×256` | G-B-Sync-R | `9.000 ms` | 快速版 |
| **Robot 36** | `8` | `320×240` | YCbCr 4:2:0 | `9.000 ms` | 奇偶行 R-Y / B-Y 交替，1500/2300 Hz 分隔符 |
| **Robot 72** | `12` | `320×240` | YCbCr 4:2:2 | `9.000 ms` | 全行双色度（约 72 s） |
| **PD50** | `93` | `320×256` | 双亮度 Y0-Cr-Cb-Y1 | `20.000 ms` | 每帧传 2 行 |
| **PD90** | `99` | `320×256` | 双亮度 Y0-Cr-Cb-Y1 | `20.000 ms` | 每帧传 2 行 |
| **PD120** | `95` | `640×496` | 双亮度 Y0-Cr-Cb-Y1 | `20.000 ms` | **ISS 国际空间站主力模式**（约 126 s） |
| **PD180** | `96` | `640×496` | 双亮度 Y0-Cr-Cb-Y1 | `20.000 ms` | 高清长帧模式（约 187 s） |

### 2.2 发射器关键设计（`sstv_tx.cpp`）
- **标准校准头**：Leader `1900 Hz` (300 ms) → Break `1200 Hz` (10 ms) → Leader `1900 Hz` (300 ms) → VIS Start `1200 Hz` (30 ms) → 7-bit LSB-first（`1100 Hz`=1, `1300 Hz`=0, 30 ms/bit）+ 偶校验位 (30 ms) → VIS Stop `1200 Hz` (30 ms)。
- **零累计斜率误差**：使用 64 位定点时间累加器精确追踪每个同步/消隐/色度/像素段边界，消除逐行取整带来的图像倾斜。
- **低失真 DDS 合成**：32 位无符号相位累加器 + Q15 正弦表线性插值（由 `dsp_abi` 的 `dds_sine_q15` 调度）。

### 2.3 接收器关键设计（`sstv_rx.cpp`）
1. **正交 FM 鉴频**：输入 PCM 与 `1700 Hz` 正交本振混频至基带 → 对称 Q15 低通 FIR（Blackman 窗，通带覆盖 `1000–2400 Hz`，抑制工频哼声与带外噪声）→ 相邻复样本共轭乘积 + 16 步定点 CORDIC `atan2` 输出 `Q8` 瞬时频率（`Hz * 256`）。
2. **VIS 自动识别与手动强制**：检测校准头并校验 7+1 偶校验自动切入对应模式，也支持跳过 VIS 直接按用户选定模式锁行同步。
3. **飞轮抗噪行同步 + ±1.0% 自动斜率校正（Auto Slant）**：
   - 使用与模式同步脉宽匹配的平滑相关/积分检测器捕捉 `1200 Hz` 行同步脉冲，单行被深衰落淹没时自动按估计行周期飞轮续扫，不卡死不丢行；
   - 持续跟踪多行实测同步脉冲间隔，利用稳健斜率估计实时补偿声卡晶振误差，在 **±10,000 ppm (±1.0%)** 时钟漂移下将整幅图像自动拉直（回归测试实测残余偏移 `< 0.25 px`）；同时支持叠加手动 `±ppm` 斜率与 `±Hz` 频偏微调。

---

## 3. 多 ISA / 硬件浮点可选加速插件体系（`src/dsp_hal/` & `plugins/`）

Windows Mobile 5/6 与 WinCE 5.0 硬件跨度极大：从无 FPU 的 ARM920T / ARMv4I、带单周期 DSP 指令的 XScale PXA270 / ARMv5TE、带硬件 VFPv2 的 ARM11 (MSM7201A / S3C6410)，一直到 HTC HD2 的 ARMv7 Snapdragon (QSD8250)。为了让同一份主程序安全榨干不同芯片的算力，同时绝不破坏旧机兼容性，`WMSSTV` 采用**纯 C ABI 插件 DLL + Win32 SEH 实测探针**方案。

### 3.1 ABI v3 契约（[src/dsp_hal/dsp_abi.h](../src/dsp_hal/dsp_abi.h)）
- 每个插件 DLL 仅导出**一个纯 C 函数**：
  ```c
  int wmsstv_dsp_query_plugin(WmsstvDspPluginInfo *out_info);
  ```
- 校验项：`abi_version == 3U`、`struct_size == sizeof(WmsstvDspPluginInfo)`、`backend_name` 非空、`self_test != NULL`、函数表非空。
- **跨编译器 ABI 隔离红线**：
  - 所有内核函数参数**只允许整型与裸数据指针**（`int16_t*`、`int32_t*`、`uint32_t*`、`wmsstv_fm_demod_state_t*`），**严禁在跨 DLL 边界按值传递 `float` / `double` 或 C++ 对象**；
  - 严禁跨 MSVC 与 CeGCC 静态链接 `.lib` / `.a`；
  - 核心加速算子表：`dds_sine_q15`（发射合成）、`sstv_fm_demod`（正交下变频+LPF+鉴频，RX 最大热点）、`fft256_mag`（256 点瀑布图频谱）、`fir_q15`、`goertzel_q15`、`nco_mix_q15`、`cordic_atan2`。

### 3.2 五枚插件 DLL 的编译与目标指令集

| 插件 DLL | 编译器与关键标志 | 目标硬件 | 核心优化指令 | `dumpbin` 必检项 |
| --- | --- | --- | --- | --- |
| `wmsstv_dsp_armv5te.dll` | VS2008 `ARMV4I` `/QRarch5t /Ot` + `armasm.exe` | PXA270/310, OMAP850, S3C2440, ARM11, ARMv7 | `SMULBB` / `SMLABB` / `SMULWB` / `QADD` | `5.00`, 仅 `COREDLL.dll`, 反汇编含 `smlabb` |
| `wmsstv_dsp_armv6.dll` | CeGCC (`arm-mingw32ce-gcc`) `-march=armv6 -mfloat-abi=soft -mno-unaligned-access -mword-relocations -O3 -nostdlib` + `wince_dll.ld` + `fix_cegcc_pe.py` | ARM11 / ARMv6（Samsung S3C6410 ARM1176JZF-S、MSM72xx ARM1136EJ-S） | 严格 4 字节对齐 `SMLAD` + 无分支 `CLZ` CORDIC + 256B 位反转 LUT / `SMULWB` FFT | `5.00`, **0 外部导入**, 含 `smlad`/`clz`/`smulwb`, **`rbit=0`, `vfp=0`** |
| `wmsstv_dsp_vfpv2.dll` | VS2008 `ARMV4I` `/QRarch5t /QRfpe- /Ot` | ARM11 / ARMv7 (S3C6410 VFP11, MSM7201A, Touch Pro2, HD2) | 硬件 VFPv2 (`fmuls` / `fadds` / `fmacs` / `flds`) | `5.00`, 仅 `COREDLL.dll`, **绝无 `d16`–`d31`** |
| `wmsstv_dsp_armv7.dll` | CeGCC (`arm-mingw32ce-gcc`) `-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mno-unaligned-access -mword-relocations -O3 -nostdlib` + `wince_dll.ld` + `fix_cegcc_pe.py` | ARMv7 Cortex-A8 (TI AM3715) / Scorpion (HTC HD2) | 严格对齐 `SMLAD` + 无分支 `CLZ` CORDIC + `RBIT` / `SMULWB` FFT（独立演进，为未来 NEON 预留） | `5.00`, **0 外部导入**, 反汇编含 `smlad`/`clz`/`smulwb`, **绝无 `d16`–`d31`** |
| `wmsstv_dsp_x86_fp.dll` | VS2008 `Win32` `/MT /O2` | Win32 x86 桌面（宿主机对照与测试） | x87/SSE 浮点（与 VFPv2 共享核心算法） | 10+20 回归全过，850×–1122× 实时 |

### 3.3 四条极易踩坑的 ARM 编译器与真机红线
1. **微软 KB947894（VS2008 VFP 开关陷阱）**：在 VS2008 `ARMV4I` 下，即使设置了架构选项，若不在命令行手动传入 **`/QRfpe-`**，编译器仍会生成慢速软件浮点调用 `__adds`/`__muls`。必须用 `dumpbin /disasm` 眼见为实确认生成了 `fmuls`/`fadds`。
2. **WM6 / WinCE 5.2 VFP 寄存器 `d0-d15` 红线**：WinCE 5.2 内核的惰性 FPU 上下文切换仅保证保存 **VFPv2 的 `d0–d15`（`s0–s31`）**；在 ARMv7 芯片上若编译出使用 `d16–d31`（NEON / VFPv3-D32）的代码，线程切换后会发生隐蔽数据踩踏！CeGCC 必须指定 `-mfpu=vfpv3-d16 -mfloat-abi=softfp`。
3. **CeGCC WinCE 6.1/6.5 加载器重定位与 `ERROR_BAD_EXE_FORMAT (193)` 陷阱**：
   - ARMv7 默认可能发射 `MOVW`/`MOVT` 立即数重定位，但 WinCE 5.x 不支持，必须附加 `-mword-relocations`；
   - CeGCC `-O3` 可能把 `sqrt()` 优化成 `COREDLL.dll` 缺失的 `sqrtf`，必须加 `-fno-math-errno` 或内联 `vsqrt.f32`；
   - **WM 6.1/6.5 (`CE 5.2 Build 19209+`) Slot-60/61 DLL 加载器**会以 `ERROR_BAD_EXE_FORMAT (193)` 拒载默认 CeGCC DLL（可写 `.text` `E0300020`、非零 `DataDirectory[IAT]`、零 `SizeOfRawData` 的 `.bss` 节、COFF 保留对齐位与 `Machine=0x01C0`）。`WMSSTV` 通过 [plugins/dsp_armv7/wince_dll.ld](../plugins/dsp_armv7/wince_dll.ld)（合并 `.bss`→`.data`、零导入）与 [scripts/fix_cegcc_pe.py](../scripts/fix_cegcc_pe.py) 彻底修复，**无需 `LoadModuleLow` 注册表魔改**即可在真实 WM6.1/6.5 设备加载运行。
4. **ARMv6 `CP15 A=1 / U=0` 严格对齐陷阱（S3C6410 真机实测踩坑）**：GCC 在 `-march=armv6 -O3` 下默认开启 `-munaligned-access`，会将相邻的 `int16_t` 写入合并为向奇数半字地址（`addr % 4 == 2`）写入的非对齐 32-bit `STR`，而在 WM6.1 ARMv6 内核严格对齐模式下会直接触发 `EXCEPTION_DATATYPE_MISALIGNMENT` 导致进程崩溃。`WMSSTV` 一方面在 [plugins/common/dsp_smlad_core.h](../plugins/common/dsp_smlad_core.h) 中通过奇偶对齐 tap 副本保证全部手写 `LDR` 100% 4-byte 对齐，另一方面在 CeGCC 编译参数强制传入 **`-mno-unaligned-access`**。

### 3.4 多真机实测对照（Unitech PA692 / 华为 EC T820 / Opticon H-21）

#### A. Unitech PA692 — TI AM3715 Cortex-A8 (ARMv7, WM6.5 `CE 5.2 Build 29153`, 388 MB RAM)

| 后端 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX / PSNR |
| --- | ---: | ---: | ---: | ---: |
| Built-in Fixed Q15 | `7 ms` | `192 ms` (`52.2× RTF`) | `28 ms` | `5763 ms` (`20.0×`) / `46.39 dB` |
| **`wmsstv_dsp_armv7.dll`** (`SMLAD` + `CLZ` + `RBIT`) | **`4 ms`** | **`37 ms` (`271.1× RTF`, 5.19×)** | **`13 ms` (`2.15×`)** | **`4177 ms` (`27.6×`, CPU 3.6%) / `46.39 dB`** |
| `wmsstv_dsp_armv5te.dll` (`armasm` `SMLABB`/`SMULBB`) | `14 ms` | `44 ms` (`228.0× RTF`, 4.36×) | `20 ms` (`1.40×`) | `5185 ms` (`22.2×`, CPU 4.5%) / `46.39 dB` |
| `wmsstv_dsp_vfpv2.dll` (VS2008 `/QRfpe-` VFPv2) | `26 ms` | `474 ms` (`21.2× RTF`) | `336 ms` | — |

#### B. 华为 EC T820 — Samsung S3C6410 ARM1176JZF-S (ARMv6Z + VFP11, WM6.1 `CE 5.2 Build 20782`, 210 MB RAM)

| 后端 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX / PD120 RX |
| --- | ---: | ---: | ---: | ---: |
| Built-in Fixed Q15 | `15 ms` | `174 ms` (`57.65× RTF`) | `61 ms` | `6236 ms` (`18.47×`) / `7238 ms` (`17.55×`) |
| **`wmsstv_dsp_armv6.dll`** (对齐 `SMLAD` + `CLZ` + LUT FFT) | **`19 ms`** | **`75 ms` (`133.75× RTF`, 2.32×)** | **`30 ms` (`2.03×`)** | **`5209 ms` (`22.12×`, CPU 4.5%) / `6135 ms` (`20.70×`, CPU 4.8%)** |
| `wmsstv_dsp_armv5te.dll` (`armasm` `SMLABB`/`SMULBB`) | `26 ms` | `97 ms` (`103.41× RTF`, 1.79×) | `38 ms` (`1.61×`) | `5402 ms` (`21.33×`, CPU 4.7%) / `6535 ms` (`19.44×`, CPU 5.1%) |
| `wmsstv_dsp_vfpv2.dll` (SEH 实测发现 VFP11!) | `35 ms` | `163 ms` (`61.54× RTF`, 1.07×) | `91 ms` | —（OEM ROM 未报 VFP 标志，全靠 SEH 识别） |
| `wmsstv_dsp_armv7.dll` (`RBIT`+`SMLAD`) | — | — | — | `SEH_ILLEGAL_INSTRUCTION` 零崩溃安全拦截 |

> **关键微架构结论**：
> - Cortex-A8 (AM3715) 配备非流水线 **VFP Lite**（`474 ms`），而 ARM1176 (S3C6410) 配备流水线 **VFP11**（`163 ms`，反超 Q15 且比 Cortex-A8 快近 3 倍！）；
> - 但在两代芯片上，纯整数双通道 **`SMLAD` + 无分支 `CLZ` CORDIC** 均全面登顶（AM3715 `5.19×`、S3C6410 `2.32×`），且 100% 免疫 WM6 `d16–d31` 上下文切换风险。因此 `Auto` 模式优先级为 **`ARMv7 -> ARMv6 -> ARMv5TE -> VFPv2 -> Built-in Q15`**。

### 3.5 Win32 SEH 实测探针与 Slot-0 节俭加载（`cpu_probe.cpp` + `plugin_loader.cpp`）
- **绝不盲信 `IsProcessorFeaturePresent()`**：部分 OEM ROM 会误报或漏报 VFP/ARMv5TE 能力。
- 加载候选 DLL 并校验 ABI 后，主程序在 `__try { ok = info.self_test(); } __except(EXCEPTION_ILLEGAL_INSTRUCTION) { ok = 0; }` 内真实执行目标指令并校验数值输出：
  - 一旦目标 CPU 不支持（如在 ARM920T 模拟器或旧机上探测 `vfpv2` / `armv7` / `armv5te`），内核抛出 `0xC000001D` 被 SEH 零崩溃捕获，记录原因 `SEH_ILLEGAL_INSTRUCTION` 并**立即调用 `FreeLibrary`** 释放 Slot-0 空间；
  - 自动模式（`Auto`）按优先级 `ARMv7 -> ARMv6 -> ARMv5TE -> VFPv2 -> Built-in Q15` 探测，保证进程内**最多仅驻留 1 枚有效 DLL**；
  - 另已在 **Opticon H-21（Qualcomm MSM7225 `ARM1136EJ-S @ 528 MHz`，无硬件 VFP）** 上完成实测：VFPv2 与 ARMv7 均被 SEH 零崩溃拦截，`wmsstv_dsp_armv6.dll` 带来 **2.32× 解调 / 2.05× FFT** 加速（详见 [HARDWARE_TEST_OPTICON_H21.md](HARDWARE_TEST_OPTICON_H21.md)）。
  - 用户也可在 `工具 → DSP 加速与跑分...` 中手动锁定任意后端并一键跑 2 秒合成音频 A/B 微基准对比加速比。
