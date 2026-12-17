# Windows Mobile / Windows CE 5.x 原生开发实战指南

本文档系统沉淀 `WMSSTV` 在 **Windows Mobile 6.x Professional**、**Windows Mobile 5.0 Standard (Smartphone)** 与 **Windows CE 5.0** 上真机/模拟器实测验证过的通用工程实践与避坑方案，旨在作为其他复古 WM/WinCE 原生 C/C++ 项目的可直接复用的参考手册。

---

## 1. 单一 ARMV4I 二进制通吃 CE 5.0 / WM 5.0 / WM 6.x

### 1.1 子系统版本陷阱（`/SUBSYSTEM:WINDOWSCE,5.00`）
- 使用 WM6 Professional SDK 默认新建的 VS2008 工程会在链接器里写入 `/SUBSYSTEM:WINDOWSCE,5.02`。这会导致生成的 EXE/DLL 在 **WM 5.0 (`5.01`)** 和 **WinCE 5.0 (`5.00`)** 上直接拒载（报“不是有效的 Pocket PC 应用程序”）。
- **解法**：在所有 `ARMV4I` 的 EXE 和插件 DLL 的 `AdditionalOptions` 中显式强制传入：
  ```text
  /SUBSYSTEM:WINDOWSCE,5.00
  ```
- 用 `dumpbin /headers <file>` 验证 `subsystem version` 为 `5.00`、`machine` 为 `1C2 (Thumb)`。

### 1.2 禁止静态链接 `aygshell.lib` 与 `imaging.lib`
- 纯 Windows CE 5.0 设备（如工业掌机、480×272 车载导航仪）通常不包含 `aygshell.dll` 或缺少部分 PocketPC 导出；静态链接 `aygshell.lib` 会让进程在入口点之前直接加载失败。
- **解法**（参考 [src/platform/wm_shell_compat.h](../src/platform/wm_shell_compat.h)）：
  - 头文件 `<aygshell.h>` 可以仅用于结构体定义（它不注入 `#pragma comment(lib)`）；
  - 运行时通过 `LoadLibraryW(L"aygshell.dll")` + `GetProcAddressW` 动态解析 `SHCreateMenuBar`、`SHInitDialog`、`SHHandleWMActivate`、`SHHandleWMSettingChange`、`SHSipInfo`、`SHSipPreference`、`SHRecognizeGesture`；
  - 检测失败时（或用户传入 `--force-ce5-shell` 模拟纯 CE5）自动降级为 `commctrl.dll` 的标准 `CommandBar_Create` 菜单栏；
  - 图片编解码弃用 COM `imaging.lib`，改用零系统依赖的 `stb_image` / `stb_image_write`。

### 1.3 静态 CRT（`/MT`）与 `HI_RES_AWARE`
- 绝大多数真机并未预装 `MSVCR90.dll` / `MFC90U.dll`，必须使用 `/MT`（Release）与 `/MTd`（Debug），并通过 `dumpbin /imports` 确认 EXE 仅导入 `COREDLL.dll`（及 `commctrl.dll`）、插件 DLL 仅导入 `COREDLL.dll`。
- 在 WinCE `.rc` 文件中务必声明：
  ```rc
  HI_RES_AWARE CEUX { 1 }
  ```
  否则 WM6 系统会对 VGA (480×640) / WVGA (480×800) 应用像素倍增模拟（画面模糊，且 `GetSystemMetrics` 返回假 240×320）。

### 1.4 WinCE 没有当前工作目录（CWD）
- WinCE 内核不支持相对路径与进程 CWD；`CreateFileW(L"config.ini", ...)` 实际会落到根目录 `\`。
- 所有配套文件路径（配置文件、插件 DLL、外部语言包、输出目录）都必须用 `GetModuleFileNameW(NULL, exe_path, MAX_PATH)` 截去文件名得到 `<exe_dir>` 后拼接。

---

## 2. 突破 32 MB Slot-0 虚拟内存墙与 64 KiB 线程栈限制

### 2.1 32 MB Slot-0 与 `>= 2 MiB` 共享大内存区
- WinCE 5.x（含 WM5/WM6）为每个进程仅分配 **32 MB（Slot 0）** 虚拟地址空间，EXE 映像、加载的 DLL、全部线程栈与 `malloc`/`HeapAlloc` 默认堆都挤在这里；打开一张 300–500 万像素 JPG（解压后 RGB 占 9–15 MB）极易瞬间 OOM。
- **关键内核机制**：在 WinCE 5.x 中，调用 `VirtualAlloc(NULL, size, MEM_RESERVE, PAGE_NOACCESS)` 且 `size >= 2 MiB` 时，内核不会从进程 32 MB Slot-0 切空间，而是直接映射到 **`0x42000000+` 全局共享大内存区**（再调用 `VirtualAlloc(base, size, MEM_COMMIT, PAGE_READWRITE)` 提交物理页）。
- **实践模式**（见 [src/platform/large_alloc.cpp](../src/platform/large_alloc.cpp)）：
  - `size >= 2 MiB` 走 `VirtualAlloc` Reserve+Commit；`size < 2 MiB` 走普通堆（防止 64 KiB 虚拟分配粒度浪费）；
  - 将 `stb_image.h` 的 `STBI_MALLOC` / `STBI_REALLOC` / `STBI_FREE` 全部重定向到该分配器，解码大图后**立即缩放至目标分辨率并释放原图**。
  - 实测地址证据：WM6 模拟器分配 2 MiB 落入 `0x52200000`，WM5 Standard 真机落入 `0x4A300000`（完全绕开 `0x00010000–0x01FFFFFF` Slot-0）。

### 2.2 64 KiB ARMV4I 栈防爆纪律
- ARMV4I 线程默认栈只有 64 KiB，且 `/O2`/`/Ot` 优化可能把多个小函数内联进同一个调用帧，一旦局部数组超过 4 KiB 跳过栈保护页就会直接无声崩溃。
- **规则**：单函数局部栈变量严禁出现 `>= 4 KiB` 的数组或结构体；大型状态机、PCM 块、FFT 缓冲、像素行一律堆分配或作为堆对象成员。

---

## 3. 窗口生命周期、SIP、休眠唤醒与防休眠电源锁

### 3.1 必须正确处理的 5 类系统事件
1. **单实例互斥**：使用具名 Mutex（`CreateMutexW(NULL, FALSE, L"WMSSTV_SingleInstance_v1")`），若 `GetLastError() == ERROR_ALREADY_EXISTS`，用 `FindWindowW(szWindowClass, NULL)`（**只按窗口类名查，不要按会随语言变化的标题栏查**）唤醒已有实例并退出。
2. **`WM_ACTIVATE` 与 `WM_SETTINGCHANGE`**：
   - `SHACTIVATEINFO sai;` 必须初始化 `sai.cbSize = sizeof(sai)`；
   - 在 `WM_ACTIVATE` 中无条件透传给 `SHHandleWMActivate`，在 `WM_SETTINGCHANGE` 中传递真实的 `wParam` / `lParam` 给 `SHHandleWMSettingChange`，并在 `SPI_SETSIPINFO` / `SETTINGCHANGE_RESET`（横竖屏旋转、软键盘弹出/收起）时重跑 `DoLayout()`。
3. **`WM_HIBERNATE`（低内存警告）**：WinCE 内存紧张时向后台窗口发送 `WM_HIBERNATE`，此时应主动刷新/释放非必需缓存并记录诊断日志。
4. **挂起唤醒音频恢复**：掌机休眠唤醒后，已打开的 `waveIn` 句柄可能进入静默失效状态；收到唤醒通知时应自动重启 RX 音频流。
5. **Smart Minimize 防僵尸进程**：WM6 点击右上角 `X` 默认只是隐藏而非关闭进程，且 WinCE 全局缓存已加载 DLL。菜单 `Exit` 与 `WM_DESTROY` 必须可靠停止工作线程、关闭 `waveIn`/`waveOut` 并释放电源锁。

### 3.2 防休眠与背光电源锁（`src/platform/power_lock.cpp`）
- 长时间无线电接收/发射（如 PD120 需 126 秒）不能在半途锁屏断电。
- **WinCE 方案**：活跃期间定期调用 `SystemIdleTimerReset()`，并动态 `GetProcAddress(coredll, L"SetPowerRequirement")` / `ReleasePowerRequirement` 申请 `L"BKL1:"` `D0` 状态（纯 CE5 若无该驱动或 API 则优雅跳过不崩溃）；停止或退出时务必释放句柄。
- **Win32 桌面方案**：调用 `SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED)`，停止时恢复 `ES_CONTINUOUS`。

---

## 4. Windows Mobile 5.0 / 6.x Standard (Smartphone) 专项适配指南

WM Standard（非触屏直板/全键盘 Smartphone，如多普达 577W/C720W、Motorola Q 等）与 WM Professional (Pocket PC) 虽同为 `ARMV4I`，但在屏幕 DPI、Shell、公共对话框与菜单模型上存在大量**文档很少明说但会致命的差异**。以下全部来自实机（`WinCE 5.1 build 1700` 中文版，240×320）真实验证：

### 4.1 QVGA 屏幕的 DPI 是 131 DPI，不是 96 DPI！
- Pocket PC 的 240×320 屏逻辑 DPI 通常为 96 DPI，但 **WM Standard 的 240×320 屏 `GetDeviceCaps(hdc, LOGPIXELSX)` 返回 `131 DPI`**（缩放因子约 `1.36×`）。
- 如果按 `scale_dpi(width, dpi)` 直接放大单排控件，原本 236 px 的单排按钮栏会被拉宽到 `319 px`，在 240 px 屏上右侧按钮直接出界、状态文字纵向裁切。
- **解法**（见 [src/ui/sstv_view.cpp](../src/ui/sstv_view.cpp)）：
  - 当竖屏客户区宽度 `w < scale_dpi(260, dpi)` 时（自动覆盖 176×220、240×320 @ 96 DPI 与 240×320 @ 131 DPI），底部控制区自动切换为**双排紧凑栏**（上排下拉框 + 2 键，下排 3 键），同时把 `SM_CXSCREEN <= 240` 时的 UI 字体高度封顶在 `12 px`。

### 4.2 `\Windows\commdlg.dll` 根本不存在！
- WM Professional (Pocket PC) 系统自带 `commdlg.dll`，因此 `GetOpenFileNameW` / `GetSaveFileNameW` 可正常弹出系统选图框。
- **WM5 Standard（以及大量精简 WinCE 5.0 ROM）中根本没有 `\Windows\commdlg.dll`**！动态或静态调用 `GetOpenFileNameW` 会直接返回失败，用户在真机上按“选图”毫无反应。
- **解法**（见 [src/ui/file_picker.cpp](../src/ui/file_picker.cpp)）：
  - 实现零 `commdlg.dll` / 零 `aygshell.dll` 依赖的轻量内置文件浏览器（基于 `FindFirstFileW` / `FindNextFileW` + `LISTBOX`，默认从 `\My Documents` 起步，支持 `[..]` 返回根目录 `\` 与 `\Storage Card`，全程 D-Pad 上/下/确认/返回与触屏双支持）；
  - 启动选图前检查：若是 Smartphone 模式，或 `\Windows\commdlg.dll` 不存在，则自动打开内置 `file_picker`；WM6 Pro / Pocket PC 与 Win32 桌面继续使用原生 `GetOpenFileNameW`。

### 4.3 双软键（Left / Right Softkey）与菜单延迟填充陷阱
- Smartphone 屏幕底部固定为左右两个软键（对应资源中只有 2 个顶层菜单栏按钮），且不支持直接拖拽滚动条或点选浮动按钮。
- **常见坑 1（菜单只剩 `"Dummy"`）**：如果程序像原版 PocketDigi 那样在 `MM_WIM_OPEN` 音频回调里才动态填充菜单项，那么启动直接进入新工作区（未启动旧声卡）时，软键菜单永远停留在 `.rc` 模板里的 `"Dummy"` 占位符！必须在 `InitInstance` 末尾主动调用一次菜单构建函数。
- **常见坑 2（`ModifyMenuW` 在 WinCE 不存在）**：WinCE 头文件没有 `ModifyMenuW`，运行期动态修改菜单文字必须改用 `SetMenuItemInfoW(hMenu, pos, TRUE, &mii)`（`MIIM_TYPE` / `MFT_STRING`），修改底部工具栏/软键标题使用 `TB_SETBUTTONINFO`。
- **常见坑 3（右软键用途）**：在 SSTV 工作区可将左软键设为“工具 / Tools”、右软键设为高频的“SSTV”菜单，切回 Digi 电传工作区时再自动切回“宏 / Macro”。

### 4.4 无触屏操作必须做到“自发现（Self-Discoverable）”
- Smartphone 没有触控笔，若快捷键藏在文档里用户根本不知道按哪个键。
- **解法**：仅在检测到 Smartphone 形态时（`SystemParametersInfo(SPI_GETPLATFORMTYPE, ...)` 返回 `"SmartPhone"`），在按钮和菜单项上自动渲染数字键徽标（如 `1 接收`、`2 发射`、`3 停止`、`4 选图`、`5 保存`，菜单项前加 `[0]`..`[7]`），同时在 `PreTranslateMessage` 中统一接管 D-Pad 焦点循环、`VK_RETURN` 以及主键盘 `0–7` / `VK_NUMPAD0..7`；Pocket PC 与桌面版保持清爽无数字编号。

### 4.5 开始菜单快捷方式路径差异（`CSIDL_PROGRAMS` vs `CSIDL_STARTMENU`）
- Pocket PC 的 CAB `%CE11%` 展开到 `\Windows\Start Menu\Programs\`（`CSIDL_PROGRAMS = 0x0002`）。
- **WM5 Standard 没有 `\Programs` 子目录**，`CeGetSpecialFolderPath(CSIDL_PROGRAMS)` 直接返回 `0`；CAB `%CE11%` 实际落到 `\Windows\Start Menu\`（`CSIDL_STARTMENU = 0x000B`）。
- 安装脚本和自动化验证（如 `test_cab_wm.ps1`）应先查 `CSIDL_PROGRAMS`，失败再回退 `CSIDL_STARTMENU`，并且兼容非英文 ROM（如中文 ROM 可能是 `\Windows\「开始」菜单`）。

---

## 5. 多分辨率横竖屏布局与高 DPI 对话框规范

1. **横竖屏动态切换**（见 [src/ui/sstv_view.cpp](../src/ui/sstv_view.cpp)）：
   - 通过 `GetClientRect` 实时判断纵横比：当 `client_w > client_h * 115 / 100`（覆盖 CE5 `480×272`、`640×240` 与 WM 滑盖横屏 `320×240`、`640×480`、`800×480`）自动切换为**左右分栏**（左侧 60% 全高图像画布 + 右侧瀑布图/按钮/状态）；否则走**上下分栏**（顶部瀑布图 + 中部等比大画布 + 底部控制栏）。
   - `WM_SIZE` 触发重排时不销毁离屏 `CreateDIBSection` 帧缓冲，旋转屏幕后已接收图像零丢失、零闪烁。
2. **模态对话框适配高 DPI、小屏与键盘**：
   - 永远根据当前 `GetSystemMetrics(SM_CXSCREEN / SM_CYSCREEN)` 与 `LOGPIXELSX` 夹紧对话框尺寸（绝不超过屏幕宽/高，兼容 176×220 / 240×320 / 480×800）；
   - 输入框获得焦点时通过 `wmsstv_sh_sip_show(hwnd, 1)` 主动拉起软键盘，关闭时收起；
   - 所有可交互控件加 `WS_TABSTOP` 且消息循环经过 `IsDialogMessageW`，保证非触屏设备方向键/确认键畅通。
3. **WM 6.1 / 6.5.0 / 6.5.3 触摸手势差异与自绘区域点击避坑**（Opticon H-21 真机实测教训）：
   - **严禁在自绘子窗口中只监听 `WM_LBUTTONUP` 而不消费 `WM_LBUTTONDOWN`**！
   - WM 6.1（如华为 EC T820 `Build 20782`）尚未引入 `TouchGWES` 手势层，裸 `WM_LBUTTONUP` 总能收到；WM 6.5.3（如 Unitech PA692 `Build 29153`）的手势回退较宽容；但早期 **WM 6.5.0（`218xx` 分支，如 Opticon H-21 `Build 21857`，叠加 2.8" VGA `~286 PPI` 高密电阻屏）** 在窗口未消费 `WM_LBUTTONDOWN` 时，按下到抬起间哪怕有几像素微颤，就会被手势中间件接管并吞掉 `WM_LBUTTONUP`。
   - **解法**：对不需要拖拽手势的自绘点击区域，直接在 **`WM_LBUTTONDOWN`** 命中时消费处理并返回 `0`（或在 `WM_LBUTTONDOWN` 中 `SetCapture(hWnd)` + 返回 `0` 显式认领输入，同标准 `BUTTON` 行为一致）。

---

## 6. 断电安全的便携 INI 持久化与存储保护

- **为什么不用注册表和 `GetPrivateProfileString`**：
  - 许多 WinCE 5.0 工业/导航设备冷重启后会自动清空 RAM 注册表；
  - WinCE 的 `coredll.dll` **根本没有** `GetPrivateProfileString` / `WritePrivateProfileString`，也没有 `MoveFileEx`。
- **原子落盘方案**（见 [src/common/ini_config.cpp](../src/common/ini_config.cpp)）：
  1. 将配置写入 `<exe_dir>\wmsstv.ini.tmp`；
  2. 调用 `FlushFileBuffers(hFile)` + `CloseHandle` 确保闪存落盘；
  3. 若原 `wmsstv.ini` 存在，先 `DeleteFileW(bak)` 再 `MoveFileW(ini, bak)` 备份；
  4. `MoveFileW(tmp, ini)` 原子替换正式文件；
  5. 成功后删除 `.bak`；若中途掉电，下次启动读取 `wmsstv.ini` 失败时自动从 `.bak` 或 `.tmp` 恢复，绝不丢配置。
- **写大文件前先查剩余空间**（见 [src/modems/sstv/sstv_image.cpp](../src/modems/sstv/sstv_image.cpp)）：
  - 保存接收 PNG 前通过 `GetDiskFreeSpaceExW` 预检至少 **256 KiB** 可用空间；写入中途失败立即删除残缺文件，避免把掌机有限的 Object Store 撑满。

---

## 7. 零外部依赖 UTF-8/UTF-16 i18n 与有界诊断日志

### 7.1 规避 WinCE `CP_UTF8` 缺失与 Win32 MBCS 混编陷阱
- 部分精简 WinCE 5.0 ROM 未内置 `MultiByteToWideChar(CP_UTF8, ...)` 码表；且工程若同时支持 Win32 MBCS (`CharacterSet="2"`) 和 WinCE UNICODE (`CharacterSet="1"`)，直接调用 `AppendMenu` / `SetWindowText` 在非中文 Windows 桌面上会乱码。
- **解法**（见 [src/common/i18n.cpp](../src/common/i18n.cpp)）：
  - 手写约 30 行的纯 C UTF-8 → UTF-16 解码器（含 BOM 处理与非法字节替换），彻底摆脱 `CP_UTF8` 依赖；
  - 所有新 UI 文字统一走显式宽字符 `*W` API（`AppendMenuW`、`SetWindowTextW`、`CreateWindowExW`、`SendMessageW`、`DrawTextW`、`MessageBoxW`、`FindResourceW(..., MAKEINTRESOURCEW(10))`）；
  - 创建 UI 字体时显式指定 `lf.lfCharSet = DEFAULT_CHARSET`，确保 WinCE GDI FontLink 能自动回退到中文/CJK 笔画字库；
  - 将默认语言包以 UTF-8 `RCDATA` 直接编入 EXE（单文件零外部依赖），同时启动扫描 `<exe_dir>\lang\*.lang` 实现零重编译扩展新语言。

### 7.2 128 KiB 有界现场诊断日志（`src/common/diag_log.cpp`）
- 复古掌机闪存空间极宝贵（常只有几 MB 剩余），无限增长的日志文件可能直接把设备拖死。
- `diag_log` 采用 Positron 同款设计：**Debug 版自动开启、Release 版默认零开销（仅传 `--diag-log` 开启）**，严格封顶 `128 KiB`（满额后停止追加并记截断标记），线程安全输出到 `\Temp\wmsstv-debug.log`（WinCE）或 `%TEMP%\wmsstv-debug.log`（Win32），便于现场取证声卡、生命周期与插件加载过程。
