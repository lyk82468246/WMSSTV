# 构建与打包指南（BUILDING）

本文档说明如何从零配置 `WMSSTV` 开发环境、分别编译 `Win32 (x86)` 与 `Windows Mobile / WinCE (ARMV4I)` 全套工程及插件、校验二进制合规性，以及生成可安装的 `.CAB` 与绿色 `.ZIP` 发布包。

---

## 1. 环境与工具链要求

本机实测探测路径详见 [toolchain_detected.md](toolchain_detected.md)。标准构建环境如下：

1. **Visual Studio 2008 (VC++ 9.0, `cl.exe 15.00`)** — 唯一权威编译器，负责 `Win32` 与 `ARMV4I` 主程序、测试靶机以及 `armv5te`/`vfpv2`/`x86_fp` 插件编译。
   - **严禁用现代 GCC/Clang/VS2022 替代验证**：VC++ 9.0 仅支持严格 C++98/C89，目标编译器本身就是兼容性边界。
2. **Windows Mobile 6 Professional SDK** — 提供 `ARMV4I` 平台头文件、基础库与 `cabwiz.exe`（`4.0.4332.0`）。
3. **Python 3** — 用于执行仓库静态合规审计（`scripts/audit_repo.py`）和 GUI 截屏像素校验（需 `Pillow`）。
4. **（可选）WSL2 + CeGCC** — 安装在 WSL2 `/opt/cegcc/bin/arm-mingw32ce-gcc`，仅用于编译实验性 ARMv7 插件 `wmsstv_dsp_armv7.dll`；若未安装，不影响其余全部主程序与插件构建。

---

## 2. 解决方案与 6 个工程结构

解决方案位于 `build/vs2008/WMSSTV.sln`（与全部 `.vcproj` 一起严格保持 **ASCII/Windows-1252 + CRLF**）：

| 工程文件 | 平台 | 产出 | 说明 |
| --- | --- | --- | --- |
| `WMSSTV.vcproj` | `Win32`, `ARMV4I` | `WMSSTV.exe` | 主程序（`/MT`, `/Ot`, `5.00`, `HI_RES_AWARE`） |
| `sstv_bench.vcproj` | `Win32` | `sstv_bench.exe` | 宿主机自动化回归实验室 |
| `arm_bench.vcproj` | `ARMV4I` | `arm_bench.exe` | 设备端性能基准 + SEH 拦截验证靶机 |
| `dsp_armv5te.vcproj` | `ARMV4I` | `wmsstv_dsp_armv5te.dll` | VS2008 `/QRarch5t` + `armasm.exe` DSP 插件 |
| `dsp_vfpv2.vcproj` | `ARMV4I` | `wmsstv_dsp_vfpv2.dll` | VS2008 KB947894 `/QRfpe-` 硬件浮点插件 |
| `dsp_x86_fp.vcproj` | `Win32` | `wmsstv_dsp_x86_fp.dll` | Win32 宿主机浮点对照插件 |

> **禁止并发调用 `devenv.com`**：VS2008 对同一 `.sln` 并发运行会损坏 `.ncb`/中间文件，始终顺序执行构建脚本。

---

## 3. 标准构建命令

### 3.1 编译 Win32 (x86) + 运行宿主机全套回归
```powershell
.\scripts\build_x86.ps1 -Configuration Release -Action Build
.\scripts\build_x86.ps1 -Configuration Debug   -Action Build
```
脚本会自动失效过期 `.res`（确保 `resources/lang/*.lang` `RCDATA` 改动被 `rc.exe` 重新打包）、调用 `devenv.com` 编译 `WMSSTV` + `dsp_x86_fp` + `sstv_bench`，随后立即运行 `sstv_bench.exe`。

### 3.2 编译 WM6 ARMV4I + 执行 `dumpbin` 合规门禁
```powershell
.\scripts\build_wm_arm.ps1 -Configuration Release -Action Build
.\scripts\build_wm_arm.ps1 -Configuration Debug   -Action Build
```
脚本编译 `WMSSTV.exe`、`arm_bench.exe`、`wmsstv_dsp_armv5te.dll` 与 `wmsstv_dsp_vfpv2.dll`，并自动对产物运行 `dumpbin /headers`、`dumpbin /imports` 与 `dumpbin /disasm` 门禁：
- Machine = `1C2 (Thumb)`；
- Subsystem version = **`5.00` (Windows CE GUI)**；
- `WMSSTV.exe` 导入表仅含 `commctrl.dll` & `COREDLL.dll`（**绝无** `AYGSHELL.dll`、`IMAGING.dll`、`MSVCR90.dll`、`MFC90U.dll`）；
- 插件 DLL 导入表**仅含 `COREDLL.dll`**；
- 反汇编验证：`armv5te` 含 `smlabb`/`smulbb`；`vfpv2` 含 `fmuls`/`fadds`/`fmacs` 且**绝无 `d16`–`d31`**。

### 3.3 （可选）WSL2 CeGCC 编译 ARMv7 插件
```powershell
wsl -e sh scripts/build_plugins_cegcc.sh
```
输出位于 `build\out\ARMV4I\Release\wmsstv_dsp_armv7.dll`（通过 `-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mword-relocations -fno-math-errno -nostdlib` + 自定义链接脚本 [plugins/dsp_armv7/wince_dll.ld](../plugins/dsp_armv7/wince_dll.ld) + [scripts/fix_cegcc_pe.py](../scripts/fix_cegcc_pe.py) 编译并规范化 PE 头，实现零 `.bss`、零外部导入，无需 `LoadModuleLow` 注册表补丁即可直接运行在 WM6.1/6.5 真机）。

---

## 4. 标准微软 `.CAB` 与绿色便携包构建

```powershell
.\scripts\build_release.ps1 -Version v1.0.0
```
该脚本基于 `packaging/wmsstv.inf` 调用 WM6 SDK 的 `cabwiz.exe`，在 `build\release\`（已 `.gitignore`）产出：
- `WMSSTV_<ver>_ARMV4I.cab`：`[CEDevice]` 设 `VersionMin=5.00`、`VersionMax=6.99`、`BuildMax=0xE0000000`，同时兼容 CE 5.0 / WM5 (Pro & Standard) / WM6.x，包含主程序、全部可用 ARM 插件 DLL、许可文档，并在 `%CE11%` 创建开始菜单快捷方式；
- `WMSSTV_<ver>_WM_CE5_Portable.zip`：零安装拷卡直跑绿色包；
- `WMSSTV_<ver>_Win32_Desktop.zip`：Win32 桌面绿色包；
- `SHA256SUMS.txt`：全部产物的 SHA-256 校验清单。
