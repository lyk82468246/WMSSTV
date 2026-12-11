# WMSSTV 系统架构设计

本文档描述 `WMSSTV` 的稳定分层架构、模块所有权、线程与并发模型、半双工声卡状态机、32 MB Slot-0 内存边界以及跨编译器插件 ABI。面向其他 WM/CE 项目的通用平台适配细节见 [WM_CE_PLATFORM_GUIDE.md](WM_CE_PLATFORM_GUIDE.md)，DSP 与插件规范见 [DSP_AND_PLUGINS.md](DSP_AND_PLUGINS.md)。

---

## 1. 分层总览与依赖方向

`WMSSTV` 严格遵循单向依赖的分层设计，所有新代码均为严格 **VC++ 9.0 (C++98 / C89)**，固定宽度类型统一由 `src/common/compat_types.h` 提供：

```text
+-------------------------------------------------------------------------+
|  UI 层 (src/ui/)                                                        |
|  - main.cpp: 主窗口、双工作区 (SSTV <-> Digi)、菜单/软键、生命周期       |
|  - sstv_view.{h,cpp}: 竖/横/Smartphone 自适应视图、瀑布图、24-bit DIB   |
|  - file_picker.{h,cpp}: 零 commdlg.dll 依赖的内置 D-Pad/触控文件选择器  |
|  - dsp_dialog.{h,cpp}: DSP 后端选择与实时 A/B 跑分对比对话框            |
|  - sstv_smoke.cpp: 呼号水印对话框、CLI 冒烟 (--smoke-*) 与 GUI 截屏门   |
+------------------------------------+------------------------------------+
                                     |  PostMessage / 临界区保护的帧缓冲
+------------------------------------v------------------------------------+
|  调制解调与会话层 (src/modems/)                                          |
|  - sstv/: sstv_modes (10 模式表), sstv_tx (64位零漂移发), sstv_rx (VIS  |
|           + 飞轮行同步 + ±1% 自动斜率), sstv_image (stb+large_alloc+    |
|           8x8 呼号水印), sstv_session (独立工作线程、频谱、离线 WAV)    |
|  - legacy/: PocketDigi 1.0.12 (PSK31/63/125, RTTY, CW, MFSK, Olivia,    |
|             Contestia, Hell, Throb, AX.25, RSID, CAT, TRX PTT)          |
+-------------------+----------------------------------+------------------+
                    |                                  |
+-------------------v--------------+  +----------------v------------------+
|  实时音频层 (src/audio/)         |  |  DSP HAL 与插件 (src/dsp_hal/)    |
|  - spsc_ringbuf.h (无锁 SPSC)    |  |  - dsp_abi.h (ABI v3 extern "C")  |
|  - audio_engine.{h,cpp}:         |  |  - dsp_generic_q15.cpp (内置基线) |
|    CALLBACK_EVENT 高优先级线程,   |  |  - cpu_probe + plugin_loader:     |
|    严格半双工 FSM (IDLE/RX/TX)    |  |    SEH 探针, Slot-0 <= 1 DLL      |
|  - sndmodem.c (传统电传兼容层)   |  |  - plugins/: armv5te/vfpv2/armv7/ |
+-------------------+--------------+  |               x86_fp (可选 DLL)   |
                    |                 +----------------+------------------+
+-------------------v----------------------------------v------------------+
|  公共与平台兼容层 (src/common/, src/platform/)                           |
|  - compat_types.h, version_info.h, ini_config.* (原子便携 wmsstv.ini)   |
|  - i18n.{h,cpp}, i18n_keys.h (RCDATA 内嵌 UTF-8 + <exe_dir>\lang\*)     |
|  - diag_log.{h,cpp} (128 KiB 有界诊断日志, --diag-log)                  |
|  - wm_shell_compat.* (动态 aygshell.dll + SIP + --force-ce5-shell)      |
|  - large_alloc.* (WinCE >= 2 MB VirtualAlloc 0x42000000+ 大内存区)      |
|  - power_lock.* (SystemIdleTimerReset + 动态 BKL1: D0 背光保持)         |
+-------------------------------------------------------------------------+
```

**关键非目标与边界约束**：
- **严禁向下层反向依赖 UI**：`src/modems/sstv/`、`src/audio/`、`src/dsp_hal/`、`src/platform/`、`src/common/` 均不得调用 GDI/USER32 窗口接口（`sstv_session` 仅通过可空 `HWND` + `WM_APP_*` 回调通知 UI，可在无头控制台测试靶机 `sstv_bench.exe` / `arm_bench.exe` 中直接链接运行）。
- **主程序零插件硬依赖**：删除全部 `wmsstv_dsp_*.dll` 后，`WMSSTV.exe` 自动使用内置 `generic_fixed_q15` 正常启动与收发。
- **传统电传模式隔离**：PocketDigi 1.0.12 原有算法保留在 `src/modems/legacy/`，除修复 VS2008 编译问题与 `sndmodem.c` 两处音频参数 Bug 外不破坏原业务逻辑。

---

## 2. 线程模型与实时性契约

在 SSTV 工作区活跃期间，进程内最多存在 **3 条协作线程**，职责严格隔离：

| 线程 | 优先级 | 职责 | 严禁执行的操作 |
| --- | --- | --- | --- |
| **UI 主线程** | `NORMAL` | Win32 消息循环、菜单/按键分发、`CreateDIBSection` 脏矩形 `BitBlt`、模态对话框 | 阻塞式 DSP 运算、同步读大 WAV、同步等待音频设备 I/O |
| **Audio I/O 线程** (`audio_engine.cpp`) | `ABOVE_NORMAL` | `WaitForSingleObject` 监听 `CALLBACK_EVENT`，在 6–8 块 `WAVEHDR` 与无锁 `spsc_ringbuf` 间搬运 PCM，更新 Peak/Clip/Overrun 计数 | 任何 DSP 计算、堆分配 (`malloc`/`new`)、磁盘 I/O、GDI/UI 调用 |
| **SSTV Worker 线程** (`sstv_session.cpp`) | `NORMAL` | RX 时从 `spsc_ringbuf` 拉取 `11025 Hz` PCM，调用 `sstv_rx_feed` 与 256 点 FFT 瀑布图计算；TX 时调用 `sstv_tx_generate` 写入 TX 环形缓冲并驱动 PTT | 直接操作 `HDC`/控件（一律先写临界区保护的帧缓冲，再 `PostMessage` 通知 UI） |

**数据流与锁层次（严防死锁）**：
1. `Audio I/O 线程` ⇄ `SSTV Worker 线程`：通过 `spsc_ringbuf` 无锁单生产者/单消费者队列解耦（零 `CRITICAL_SECTION`，仅使用 VC98/ARM 安全的内存屏障）。
2. `SSTV Worker 线程` → `UI 主线程`：Worker 在 `CRITICAL_SECTION` 内写入单行 RGB24 像素或频谱行并立即释放锁，随后调用异步 `PostMessageW(hwnd, WM_APP_SSTV_*, ...)`（绝不用 `SendMessage` 阻塞等待 UI 线程，避免停止会话 `WaitForSingleObject(worker_thread)` 时发生 UI⇄Worker 互锁）。
3. **停止序列**：UI 线程先置位停止事件/标志，等待 Worker 退出（或带超时清理），再关闭 `audio_engine` 并释放 `power_lock`。

---

## 3. 双工作区与严格半双工声卡状态机

Windows Mobile / WinCE 音频驱动普遍不支持稳定全双工（同时打开 `waveIn` 与 `waveOut` 极易触发驱动静默、死锁或重启）。因此 `WMSSTV` 在两个层面强制**严格互斥**：

### 3.1 工作区级声卡互斥（SSTV ↔ Digi）

```text
  [Digi Workspace (sndmodem.c)]
        |  1. sndmodem_stop_recording() / sndmodem_stop_playing()
        |  2. 隐藏传统瀑布/文本框，显示 sstv_view
        v
  [SSTV Workspace (audio_engine + sstv_session)]
        |  1. sstv_session_stop() -> 停止 worker + wmsstv_audio_stop()
        |  2. 释放 power_lock，隐藏 sstv_view，恢复传统控件
        |  3. sndmodem_start_recording()
        v
  [Digi Workspace]
```

### 3.2 `audio_engine` 内部半双工状态机

```text
        start_rx()                 stop()
  IDLE ------------> RX -------------------------> IDLE
   |                                                ^
   | start_tx()                                     | stop() / TX 播放完毕
   +---------------> TX ----------------------------+
```

- 任何 `RX -> TX` 切换必须完整执行：`waveInReset` → `waveInUnprepareHeader`（全部 8 块 `WAVEHDR`）→ `waveInClose` → 确认进入 `IDLE` → 再 `waveOutOpen` + `waveOutPrepareHeader`。
- 任何 `TX -> RX` 切换必须等最后一块 TX 音频送出或显式中止后：`waveOutReset` → `waveOutUnprepareHeader` → `waveOutClose` → 再重新打开 `waveIn`。
- 挂起唤醒（`WM_USER_WAKEUP`）后若 SSTV 此前处于 RX，由 `sstv_view_on_wakeup` 自动重置并重开 `waveIn`，避免休眠导致声卡句柄失效静默。

---

## 4. 内存与栈安全边界（WinCE 32 MB Slot-0 与 64 KiB 栈）

Windows CE 5.x / Windows Mobile 5.0 / 6.x 采用单进程 **32 MB Slot-0** 虚拟地址模型（代码、DLL、全部线程栈与进程默认堆共享同一 32 MB 空间），且 ARMV4I 线程默认栈仅 **64 KiB**。`WMSSTV` 对此实行三条硬边界：

1. **大缓冲分级路由（`src/platform/large_alloc.{h,cpp}`）**：
   - `size >= 2 MiB`（`WMSSTV_LARGE_ALLOC_THRESHOLD`）：通过 `VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS)` + `MEM_COMMIT` 分配。WinCE 内核自动将 `>= 2 MiB` 的匿名保留区放入 `0x42000000+` 共享大内存区（WM6 模拟器实测 `0x52200000`，WM5 Standard 实测 `0x4A300000`），**零占用 32 MB Slot-0**。
   - `size < 2 MiB`：走 8 字节对齐的普通堆分配，避免触发 WinCE 64 KiB 虚拟页粒度碎片。
   - `stb_image.h` 的 `STBI_MALLOC` / `STBI_REALLOC` / `STBI_FREE` 全部重定向到 `wmsstv_large_alloc` / `realloc` / `free`，加载数百万像素手机相册 JPG/PNG 时先落入共享大内存区，**缩放至目标 SSTV 分辨率（最大 640×496 ≈ 930 KiB）后立刻释放原图**。
2. **Slot-0 DLL 节俭加载（最多驻留 1 个加速插件）**：
   - `plugin_loader.cpp` 按优先级依次尝试 `<exe_dir>\wmsstv_dsp_*.dll`，凡 ABI 校验或 SEH 探测失败的 DLL **立即 `FreeLibrary`**，运行时只保留 1 个有效插件（或不加载任何插件）。
3. **64 KiB 栈防爆**：
   - 所有大型结构体（`wmsstv_sstv_rx_t`、`wmsstv_sstv_tx_t`、`wmsstv_audio_engine_t`、FFT 缓冲、PCM 块、像素行缓冲）一律堆分配或作为堆结构体成员；单函数局部变量严格控制在 `< 4 KiB`，防止 `/O2`/`/Ot` 内联后跳过栈保护页触发静默崩溃。

---

## 5. 统一二进制、路径解析与配置持久性

| 约束项 | 设计方案 | 关键文件 |
| --- | --- | --- |
| **单一 ARMV4I 二进制通吃 CE5/WM5/WM6** | WM6 Pro SDK 编译 + `/SUBSYSTEM:WINDOWSCE,5.00` + 静态 `/MT` + `HI_RES_AWARE CEUX {1}` | `build/vs2008/WMSSTV.vcproj`, `src/ui/wmsstv_ce.rc` |
| **零静态 Shell/图片库依赖** | 禁止链接 `aygshell.lib`/`imaging.lib`；运行时 `LoadLibraryW(L"aygshell.dll")` 动态探测，缺失时自动降级 `CommandBar` | `src/platform/wm_shell_compat.{h,cpp}` |
| **零 CWD 假设** | WinCE 无当前工作目录；所有配置、插件、语言包、保存图片路径一律从 `GetModuleFileNameW(NULL, ...)` 派生 `<exe_dir>\...` | `src/common/ini_config.cpp`, `src/dsp_hal/plugin_loader.cpp`, `src/common/i18n.cpp` |
| **断电/冷重启安全配置** | 零注册表依赖，统一写入 `<exe_dir>\wmsstv.ini`；采用 `.tmp` + `FlushFileBuffers` + `.bak` 轮换 + `MoveFileW` 原子落盘 | `src/common/ini_config.{h,cpp}` |
| **单文件零依赖 + 可扩展 i18n** | 内置 `en-US` / `zh-CN` 作为 UTF-8 `RCDATA` 编入 EXE，纯 C 解码 UTF-8→UTF-16（不依赖 WinCE `CP_UTF8`）；启动自动扫描 `<exe_dir>\lang\*.lang` | `src/common/i18n.{h,cpp}`, `src/common/i18n_keys.h`, `resources/lang/*.lang` |

---

## 6. 仓库目录结构

```text
WMSSTV/
├── AGENTS.md                   # 硬性工程契约（VC9/WM5-6-CE5/32MB/64KB/SEH）
├── build/vs2008/               # VS2008 解决方案与 6 个工程 (.sln/.vcproj, ASCII+CRLF)
├── docs/                       # 工程参考文档（本目录）
├── packaging/                  # cabwiz.exe 安装包清单 (wmsstv.inf)
├── plugins/                    # 4 个独立可选 DSP 加速插件 DLL
│   ├── dsp_armv5te/            #   VS2008 armasm.exe (SMULBB/SMLABB/QADD)
│   ├── dsp_vfpv2/              #   VS2008 KB947894 (/QRfpe-, d0-d15)
│   ├── dsp_armv7/              #   CeGCC (-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp)
│   └── dsp_x86_fp/             #   Win32 x86 宿主机浮点对照插件
├── resources/lang/             # 内置 UTF-8 语言包 (en-US.lang, zh-CN.lang)
├── scripts/                    # 构建、CeGCC、CAB 打包、RAPI 1 设备门禁与仓库审计脚本
├── src/
│   ├── audio/                  # 无锁 SPSC RingBuffer + CALLBACK_EVENT 音频引擎 + 传统 sndmodem
│   ├── common/                 # compat_types, ini_config, i18n, diag_log, version_info
│   ├── dsp_hal/                # ABI v3, 通用 Q15 基线, CPU/SEH 探针, 动态插件加载器
│   ├── modems/                 # sstv/ (10 模式全套收发+图像+会话) & legacy/ (PocketDigi)
│   ├── platform/               # wm_shell_compat, large_alloc, power_lock
│   └── ui/                     # main, sstv_view, file_picker, dsp_dialog, sstv_smoke, .rc
├── tests/
│   ├── sstv_bench/             # Win32 x86 宿主机全套自动化回归实验室
│   └── arm_bench/              # WM/CE 设备端性能基准 + SEH 拦截验证靶机
├── third_party/                # PicoSSTV (MIT 参考) & stb_image / stb_image_write
└── upstream/                   # 原版 PocketDigi 1.0.12 只读参照（GPLv2）
```
