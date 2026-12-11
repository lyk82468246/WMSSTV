# 测试与自动化验收门禁指南（TESTING）

`WMSSTV` 建立了 **四层自动化质量门禁**：静态仓库审计 → 宿主机双后端全回归 → WM/CE 设备端 RAPI 1 自动化门禁（性能/SEH/端到端冒烟/实窗截屏/CAB 真安装升级）→ 人工真机实战验收。

---

## 1. 第一层：仓库静态合规审计（提交前必跑）

```powershell
python scripts\audit_repo.py
```

校验内容包括：
1. `build/vs2008/*.sln` 与 `*.vcproj` 必须为纯 ASCII + CRLF（无裸 LF、无 UTF-8 非 ASCII 字符）；
2. 严禁任何 `.vcproj` 静态链接 `aygshell.lib` 或 `imaging.lib`；
3. 所有 `ARMV4I` 配置必须包含 `/SUBSYSTEM:WINDOWSCE,5.00` 且绝不包含 `5.02`；
4. `resources/lang/en-US.lang` 与 `zh-CN.lang` 键集必须与 `src/common/i18n_keys.h` 100% 对齐，且每一个键的 `printf` 格式化占位符序列完全一致；
5. 核心源码严守 VC++ 9.0 C++98 红线（禁止 `nullptr`、`<cstdint>`、`<atomic>`、`<thread>` 等）；
6. 文档 UTF-8 编码与 Markdown 相对路径链接有效性。

---

## 2. 第二层：宿主机自动化回归实验室（`sstv_bench.exe`）

通过 `scripts\build_x86.ps1` 自动构建并运行，也可直接执行：

```powershell
.\build\out\bin\Win32\Release\sstv_bench.exe
```

### 2.1 必过测试项与硬指标
1. **基础设施单测**：`compat_types` 宽度校验、`large_alloc`（`< 2 MB` 堆与 `>= 2 MB` VirtualAlloc 边界与 realloc/free 计数）、`spsc_ringbuf` 多线程并发 2,000,000 样本 0 错位/0 丢失、`audio_engine` 状态机与 Peak/Clip 计数。
2. **持久化与多语言单测**：`ini_config` 原子落盘往返与 `.bak` 断电恢复、`diag_log` 128 KiB 封顶截断、`i18n` 全键查表 + `LANGID` 自动探测 + 外部 `.lang` 回退加载。
3. **图像与水印单测**：`sstv_image` QSL 测试卡生成、8×8 点阵呼号水印、多像素图缩放后原图立即释放校验。
4. **全 10 种模式干净信道闭环（`11025 Hz`）**：
   - VIS 自动识别率 **100%**；
   - RGB 模式（Martin M1/M2、Scottie S1/S2）PSNR **>= 30 dB**；
   - 色度下采样模式（Robot 36/72、PD50/90/120/180）总体 PSNR **>= 26 dB**、亮度 Y 通道 **>= 30 dB**。
5. **20 项恶劣信道压测**（覆盖 Martin M1、Scottie S1、Robot 36、PD120）：
   - **AWGN 噪声 (`SNR = 12 dB`)**：VIS 正常锁定，无丢行错位，PSNR **>= 20 dB**；
   - **SSB 调谐频偏 (`+25 Hz` / `-25 Hz`)**：VIS 正常锁定且图像清晰可辨；
   - **老掌机晶振漂移 (`+1.0%` / `-1.0%`，即 ±10,000 ppm)**：Auto Slant 自动拉直，整幅图顶部到底部竖直条水平残余偏移 **< 3 px**（实测 `< 0.25 px`）。
6. **双后端 A/B 与 ABI 拒绝验证**：上述 10+20 项在内置定点 `generic_fixed_q15` 与外部插件 `wmsstv_dsp_x86_fp.dll` 下**各完整跑一遍并全部 PASS**，同时验证错误 ABI 版本插件被安全拒绝。

### 2.2 导出 WAV/PNG 供第三方软件（MMSSTV / Robot36 App）交叉验货
```powershell
.\build\out\bin\Win32\Release\sstv_bench.exe --export-samples tmp\sstv_samples
```
将在 `tmp\sstv_samples\` 生成 `martin_m1.wav`、`scottie_s1.wav`、`robot36.wav`、`pd120.wav` 及对应解码 PNG，可直接用手机 Robot36 App 或桌面 MMSSTV 播放/解码交叉验证。

---

## 3. 第三层：32 位 RAPI 1 真机 / 模拟器自动化门禁

所有设备端脚本统一通过 **32 位 SysWOW64 PowerShell** 复用宿主机 WMDC 当前已连接的 USB 真机或 DMA 模拟器会话（不强绑 VMID、绝不擅自重启或杀掉 WMDC 服务）。运行前请先在 WMDC 界面确认设备已显示“已连接”。

| 脚本 | 推送内容与执行目标 | 验收内容 |
| --- | --- | --- |
| `.\scripts\run_arm_bench.ps1` | `arm_bench.exe` + 全部 ARM 插件 DLL | 实测 `LargeAlloc` 落入 `0x42000000+` 大内存区；测 Martin M1 / Scottie S1 / Robot 36 / PD120 端到端实时倍率（RTF）；逐个探测 `armv5te` / `vfpv2` / `armv7` 插件，验证不支持硬件指令时通过 Win32 SEH 零崩溃拦截并 `FreeLibrary` |
| `.\scripts\run_wm_smoke.ps1` | `WMSSTV.exe` + `robot36.wav` | 在真机/模拟器真实运行主程序 `--smoke-decode`（WAV → `sstv_rx` → 24-bit DIB → PNG）与 `--smoke-tx-card`（测试卡 + 呼号水印 → `sstv_tx` → WAV），拉回 `tmp\wm_smoke\` 验证合法性与跨平台像素一致性 |
| `.\scripts\run_wm_gui_gate.ps1` | Win32 宿主机 + 设备端 `WMSSTV.exe` | 真实创建主窗口并抓取竖屏（`gui_portrait.png`）、纯 CE5 降级（`gui_ce5.png`）与横屏（`gui_landscape_480x272.png`），用 Python/Pillow 自动校验分辨率、非全黑/全白、彩色像素分布、中文/英文切换以及进程退出无残留 |
| `.\scripts\test_cab_wm.ps1` | `build\release\WMSSTV_*_ARMV4I.cab` | 在设备上预埋 `wmsstv.ini` 与 `SavedSSTV\keep.txt`，调用 `wceload.exe` 执行真实安装/升级，验证 EXE、全部插件 DLL 与开始菜单快捷方式（兼容 PocketPC `\Programs` 与 Smartphone `\Start Menu`）落地、**用户配置与图片不被覆盖**，并直接从安装目录运行冒烟验证 |

---

## 4. `WMSSTV.exe` 内置测试与现场诊断 CLI 参数

除常规双击进入 GUI 外，`WMSSTV.exe` 支持以下轻量参数（全部兼容 Win32 与 WinCE）：

| 参数 | 用途 |
| --- | --- |
| `--lang <code>` | 临时覆盖界面语言（如 `--lang zh-CN`、`--lang en-US` 或外部 `<exe_dir>\lang\<code>.lang`） |
| `--force-ce5-shell` | 强制屏蔽 `aygshell.dll`，在 WM6/WM5 机器上真实模拟纯 Windows CE 5.0 `CommandBar` 外观与交互 |
| `--diag-log` | 在 Release 构建中按需启用 128 KiB 有界诊断日志（写入 `\Temp\wmsstv-debug.log` 或 `%TEMP%\wmsstv-debug.log`） |
| `--smoke-decode <in.wav> <out.png> <log.txt>` | 无头执行 WAV 解码 → 24-bit DIB → PNG 输出并写耗时/内存日志后退出 |
| `--smoke-tx-card <callsign> <mode> <out.wav> <log.txt>` | 生成带呼号水印的测试卡并编码为标准 SSTV WAV 落盘后退出 |
| `--gui-capture <in.wav> <out_dir>` | 启动真实主窗口解码绘图、依次截取竖屏/CE5/横屏 PNG 供像素门禁检查后干净退出 |

---

## 5. 第四层：真机实战人工验收清单

在物理 WM5 / WM6 / CE5 设备上部署后，建议重点手测以下 6 项：
1. **双工作区切换与声卡互斥**：在 `SSTV` 与 `Digi (Teletype)` 间连续切换 3 次，确认麦克风/瀑布图均恢复活跃且无报错。
2. **软键与非触屏操作（Smartphone / 实体按键机）**：确认左软键（`工具` / `Tools`）和右软键（`SSTV` / `宏`）菜单完整无 `Dummy`；按数字键 `1`–`5` 与方向键可完成接收、发射、停止、打开内置选图器、保存 PNG。
3. **声学耦合实战收发**：用手机播放 `tmp\sstv_samples\robot36.wav` / `pd120.wav` 对准掌机麦克风，确认 `Auto (VIS)` 自动识别、瀑布图标尺对齐、图像无明显斜率偏移且自动保存到 `<exe_dir>\SavedSSTV\`；调整麦克风音量确保不触发红色 `CLIP`。
4. **大图加载与 32 MB 内存压力**：打开 200 万–500 万像素 JPG 照片，叠加呼号水印发射并观察 `关于` 对话框中剩余虚拟内存是否平稳无泄漏。
5. **硬件加速插件跑分**：打开 `工具 → DSP 加速与跑分...`，点击 `运行跑分`，确认硬件支持机型（ARMv5TE / ARM11 VFPv2 / HD2 ARMv7）自动选中对应插件且加速比 `> 1.0×`，旧机则安全回退内置 Q15。
6. **退出清理与冷重启**：执行菜单 `退出` 后在任务管理器确认无残留 `WMSSTV.exe`；重启应用确认语言、呼号、模式、DSP 偏好已从 `wmsstv.ini` 完整恢复。
