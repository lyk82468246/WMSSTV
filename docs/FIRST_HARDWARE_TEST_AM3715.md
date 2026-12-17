# 首次真实硬件实测报告：Unitech PA692（TI AM3715 / ARMv7 Cortex-A8 / WM6.5）

本文档完整记录 `WMSSTV` 首次脱离仿真器、连接**真实物理 Windows Mobile ARMv7 硬件（Unitech PA692）**进行端到端压测、跨编译器插件调优与实窗截屏验收的全过程、真实数据与现场排坑结论。

---

## 1. 测试设备与软件环境档案

| 项目 | 实测读数 |
| --- | --- |
| **设备型号** | **Unitech PA692**（工业级手持终端） |
| **处理器（SoC / 核心）** | **TI AM3715**（Sitara / OMAP36xx 家族，ARMv7-A **Cortex-A8**，含 VFP Lite 与 PowerVR SGX530） |
| **操作系统** | Windows Mobile 6.5 简体中文 ROM（`WinCE 5.2 Build 29153`） |
| **系统内存** | `TotalPhys = 388,092 KB`（约 379 MB），测试时 `AvailPhys ≈ 320,900 KB`，`AvailVirt = 29,696 KB` |
| **屏幕与 DPI** | **WVGA `480×800` @ `192 DPI`**（2.0× 高清缩放，`HI_RES_AWARE CEUX {1}` 1:1 点对点渲染） |
| **OS 报告特性掩码** | `os_feat = 0x0000001B`（`ARMV4I | ARMV5TE | VFPV2 | ARMv7` 全部就绪） |
| **Shell 动态探测** | `aygshell.dll` 动态加载成功（零静态 `aygshell.lib`），且支持 `--force-ce5-shell` 降级 `CommandBar` |
| **连接通道** | 宿主机 WMDC + 32 位 SysWOW64 PowerShell RAPI 1（零 VMID 绑定） |
| **测试基线与终版提交** | 初始基线 `43ff39d` → 实机排坑与优化终版 `87b3fec` |

---

## 2. 基础平台与 32 MB Slot-0 实测验证

1. **Slot-0 逃逸验证（`large_alloc`）**：
   - 真机分配 `2 MiB` 落入 **`0x60800000`**，`4 MiB` 落入 **`0x60A00000`**，完全位于 `0x42000000+` 共享大内存区，零占用 32 MB Slot-0 虚拟空间。
2. **ARM 弱内存序多线程无锁环形缓冲（`spsc_ringbuf`）**：
   - 双线程连续传递 `200,000` 个递增样本 **0 错位、0 丢失**（`[PASS]`）。
3. **主程序 `WMSSTV.exe` 端到端无头冒烟（`--smoke-decode` / `--smoke-tx-card`）**：
   - 解码 `robot36.wav` → 24-bit `CreateDIBSection` → PNG 落盘 → 回读验证：`240/240` 行全绿，`2,761 ms`，`large_alloc_active=0`，**`SMOKE_PASS`**；
   - 生成 QSL 测试卡 + 呼号水印 → 编码 `813,910 B` WAV：`1,930 ms`，**`SMOKE_PASS`**。

---

## 3. 真机四后端 DSP 同场实测成绩单（11025 Hz）

在真实 TI AM3715 上对 **内置纯定点基线** 以及 **3 枚独立可选插件 DLL** 进行了同机 A/B 微基准（10.03 s 音频）与端到端 SSTV 收发实测：

| 后端（DLL） | 编译器与核心指令集 | 10s `dds` | 10s `sstv_fm_demod` | `fft256` | Martin M1 RX (115.2s) | PD120 RX (127.0s, 640×496) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| **Built-in Q15**（内置） | VS2008 `ARMV4I /Ot` 纯定点 C | `7 ms` | `192 ms` (`52.2×`) | `28 ms` | `5763 ms` (`20.0×`, `46.39 dB`) | `6339 ms` (`20.0×`, `33.86 dB`) |
| **`wmsstv_dsp_armv7.dll`**（终版） | **CeGCC ARMv7 `SMLAD` + 无分支 `CLZ` + `RBIT`** | **`4 ms` (`2508×`)** | **`37 ms` (`271.1×`, 5.19×)** | **`13 ms` (`2.15×`)** | **`4177 ms` (`27.6×`, CPU `3.6%`, `dPSNR=0.001 dB`)** | **`5621 ms` (`22.6×`, CPU `4.4%`, `dPSNR=0.000 dB`)** |
| **`wmsstv_dsp_armv5te.dll`** | VS2008 `armasm.exe` `SMLABB`/`SMULBB`/`QADD` | `14 ms` | `44 ms` (`228.0×`, `4.36×`) | `20 ms` (`1.40×`) | `5185 ms` (`22.2×`, CPU `4.5%`, `dPSNR=0.001 dB`) | `5068 ms` (`25.1×`, CPU `4.0%`, `dPSNR=0.000 dB`) |
| `wmsstv_dsp_armv7.dll`（初版浮点对照） | CeGCC ARMv7 + 标量 VFPv3-D16 (`vsqrt.f32`) | `16 ms` | `398 ms` (`25.2×`) | `81 ms` | `7790 ms` (`14.8×`, `46.40 dB`) | — |
| `wmsstv_dsp_vfpv2.dll` | VS2008 `/QRarch5t /QRfpe-` 标量 VFPv2 | `26 ms` | `474 ms` (`21.2×`) | `336 ms` | — | — |

> **关键精度结论**：两个整数 SIMD 插件（`armv7_smlad_simd` 与 `armv5te_asm_dsp`）在 Martin M1 与 ISS 主力高清模式 PD120 (`640×496`) 上与参考基线的 PSNR 偏差均控制在 **`0.000–0.001 dB`**，几乎字节级等价，而真实接收时的 CPU 占用仅 **`3.6%–4.5%`**。

---

## 4. 首次真机实测抓出的 4 个“模拟器测不出的”硬核问题与现场解决

### 4.1 攻克 CeGCC DLL 在 WM6.5 真机报 `LOADLIB_ERR_193`（零 `LoadModuleLow` 魔改）
- **现场现象**：在 ARM920T 模拟器上无法验证的 CeGCC 插件 `wmsstv_dsp_armv7.dll`，首次推上 WM6.5 (`Build 29153`) 真机时 `LoadLibraryW` 返回失败；补打精确 `GetLastError()` 后锁定为 **`193` (`ERROR_BAD_EXE_FORMAT`)**。
- **定位到的全部 PE 根因**：
  1. CeGCC `-O3` 把 `sqrt()` 隐式优化为 `COREDLL.dll` 中不存在的 `sqrtf`，且默认 CRT 拖入 `_fcloseall` / `_getstdfilex` / `vfprintf`；
  2. WM6.1/6.5 (`CE 5.2 Build 19209+`) Slot-60/61 DLL 加载器拒载 CeGCC 默认产出的可写 `.text` 段（`E0300020`）、COFF 保留对齐位（`0x00F00000`）、非零 `DataDirectory[IAT]`、零 `SizeOfRawData` 的 `.bss` 节以及 `Machine=0x01C0`。
- **彻底解决**：编写自定义链接脚本 [plugins/dsp_armv7/wince_dll.ld](../plugins/dsp_armv7/wince_dll.ld)（合并 `.bss`→`.data`、丢弃 `.idata` 与 `.drectve`）和 PE 规范化脚本 [scripts/fix_cegcc_pe.py](../scripts/fix_cegcc_pe.py)，并使 `dsp_armv7.c` 做到 **0 外部 DLL 导入**。改造后，**无需修改设备 `LoadModuleLow` 注册表**，VS2008 主程序直接动态加载 CeGCC ARMv7 DLL 一次成功（`loaded=1, reason=OK`）！

### 4.2 实证 Cortex-A8 “VFP Lite” 陷阱并重做 `armv7_smlad_simd`
- **现场现象**：`wmsstv_dsp_vfpv2.dll` 与初版浮点 `wmsstv_dsp_armv7.dll` 均通过 SEH 正常运行，但在 TI AM3715 (Cortex-A8) 上却比整数定点慢 **2×–10×**（`474 ms` vs `44 ms`）。
- **微架构真相**：Cortex-A8 的标量 VFP（VFP Lite）为非流水线实现（7–10 周期阻塞），且 `int` ↔ `float` 跨寄存器堆搬运有 15–20 周期管线排空惩罚；而整数 ALU 是双发射超标量流水线。
- **彻底解决**：将 `wmsstv_dsp_armv7.dll` 重构为纯整数 **ARMv7 `SMLAD`（单周期双 `16×16` 乘加 + 硬件非对齐 `ldr`）+ 无分支 `CLZ` CORDIC（消除 Cortex-A8 13 周期分支误预测）+ `RBIT`/`SMULWB` FFT**，10s 解调飙升至 **`37 ms`（`271.1× RTF`，5.19× 加速）**，`fft256` 压缩至 **`13 ms`（2.15× 加速）**，并 100% 免疫 WM6 `d16–d31` 上下文切换风险。同时修正 `Auto` 优先级为 **`ARMv7 -> ARMv5TE -> VFPv2 -> Built-in Q15`**。

### 4.3 发现并修复 WVGA `192 DPI` 极限横屏裁底
- 真机 `480×800` 为 **`192 DPI`（2.0×）**，在模拟 CE5 `480×272` 横屏时，右侧 3 排按 2× 放大的按钮挤压了底部状态行导致轻微裁底；已在 [src/ui/sstv_view.cpp](../src/ui/sstv_view.cpp) 中根据窗口实际高度动态压缩横屏按钮高度，修复后完整居中无裁切。

### 4.4 修复 `--gui-capture` 被真机前台窗口遮挡
- 首次抓图时真机前台开着另一个终端应用，遮挡了 `WMSSTV` 竖屏主窗；在 [src/ui/sstv_smoke.cpp](../src/ui/sstv_smoke.cpp) 截屏前增加 `SetForegroundWindow` + `BringWindowToTop` + `UpdateWindow` 后，三组实机截图全部一次通过像素门禁（`ALL GUI SCREENSHOT GATES PASSED`）。

---

## 5. TI AM3715 真机实窗截图（WVGA `192 DPI` 实拍）

### 5.1 竖屏主界面（`480×696`，WM6.5 中文 ROM + 动态 `aygshell.dll`）
![TI AM3715 WM6.5 竖屏主界面](assets/first_hardware_test/am3715_portrait_480x696.png)

### 5.2 横屏左右分栏（`480×272` @ `192 DPI` 修复后）
![TI AM3715 192 DPI 横屏左右分栏](assets/first_hardware_test/am3715_landscape_480x272.png)

### 5.3 纯 WinCE 5.0 降级模式（`--force-ce5-shell`，`480×738` 标准 `CommandBar`）
![TI AM3715 纯 CE5 降级模式](assets/first_hardware_test/am3715_ce5_fallback_480x738.png)

---

## 6. 复现命令

```powershell
# 1. 重编 CeGCC ARMv7 SMLAD 插件 + VS2008 ARMV4I 主程序与插件
wsl -e sh scripts/build_plugins_cegcc.sh
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Build

# 2. 连接设备后运行真机四后端基准与实窗截屏门禁
.\scripts\run_arm_bench.ps1 -Configuration Release
.\scripts\run_wm_gui_gate.ps1 -Configuration Release
```
