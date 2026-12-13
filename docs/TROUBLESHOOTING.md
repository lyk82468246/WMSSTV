# 故障排查与排坑手册（TROUBLESHOOTING）

遇到构建、部署、RAPI 通道、WM5/WM6/CE5 兼容性或电台音频异常时，请先核对运行中的二进制身份（Git 提交、配置 Release/Debug、旧进程是否已真正退出而非 Smart Minimize），再对照下文症状快速定位。

---

## 1. 构建与资源编译问题

### 1.1 修改 `resources/lang/*.lang` 后 EXE 内文字未更新
- **现象**：改了中文或英文 `.lang` 文件，但编译出的 `WMSSTV.exe` 还是旧翻译。
- **原因**：VS2008 增量构建有时不会跟踪 `.rc` 内部 `RCDATA` 引用的外部文本文件时间戳，导致跳过 `rc.exe`。
- **解法**：始终通过 `.\scripts\build_x86.ps1` / `.\scripts\build_wm_arm.ps1` 编译（脚本会自动删除 `build\out\obj\WMSSTV\...\*.res` 强制重编资源），或在 VS2008 中 Rebuild。

### 1.2 WinCE 编译报 `ModifyMenuW` 未声明 / Win32 编译报 `FindResourceW` `C2664`
- **原因**：
  - WinCE SDK 头文件不提供 `ModifyMenuW`；
  - `WMSSTV.vcproj` 的 Win32 配置为 MBCS (`CharacterSet="2"`)，宏 `RT_RCDATA` 展开为 `LPSTR`，不能直接传给 `FindResourceW`。
- **解法**：WinCE 动态改菜单文字改用 `SetMenuItemInfoW`（`MIIM_TYPE` / `MFT_STRING`）；资源查找显式使用 `MAKEINTRESOURCEW(10)`。

### 1.3 VS2008 报语法错误或 `.vcproj` 无法加载
- **原因**：VC++ 9.0 仅支持严格 C++98/C89；另外 `.sln`/`.vcproj` 若被编辑器写成 UTF-8 非 ASCII 或 Unix LF 换行，VS2008 可能静默拒绝打开。
- **解法**：先运行 `python scripts\audit_repo.py`，可一次性揪出非 ASCII、裸 LF、C++11 关键词与错误子系统版本。

### 1.4 VFPv2 插件反汇编里出现 `__adds` / `__muls` 或 `d16`–`d31`
- **原因**：触发了微软 **KB947894**（漏传 `/QRfpe-`）或 CeGCC 漏传 `-mfpu=vfpv3-d16`。
- **解法**：核对 `dsp_vfpv2.vcproj` 命令行含 `/QRarch5t /QRfpe- /Ot`，CeGCC 含 `-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=softfp -mword-relocations`，并用 `dumpbin /disasm` 复验。

### 1.5 CeGCC DLL 在 WM6.1/6.5 真机报 `LOADLIB_ERR_193`（`ERROR_BAD_EXE_FORMAT`）
- **原因**：WM6.1/6.5 (`CE 5.2 Build 19209+`) 的 Slot-60/61 DLL 加载器会拒载默认 CeGCC `ld` 产出的可写 `.text` 段（`E0300020`）、非零 `DataDirectory[IAT]`、零 `SizeOfRawData` 的 `.bss` 节以及缺失的 `COREDLL.dll` `sqrtf` 导入。
- **解法**：使用 [scripts/build_plugins_cegcc.sh](../scripts/build_plugins_cegcc.sh) 构建，其内置 `-fno-math-errno`、自定义链接脚本 [plugins/dsp_armv7/wince_dll.ld](../plugins/dsp_armv7/wince_dll.ld) 与 [scripts/fix_cegcc_pe.py](../scripts/fix_cegcc_pe.py)，无需修改设备 `LoadModuleLow` 注册表即可直接加载。

---

## 2. 真机与模拟器运行时问题

### 2.1 在 WM5 或 WinCE 5.0 上提示“不是有效的 Pocket PC 应用程序”或找不到组件
- **排查**：
  1. 运行 `dumpbin /headers WMSSTV.exe` 确认 `subsystem version` 是 **`5.00`** 而非 `5.02`；
  2. 运行 `dumpbin /imports WMSSTV.exe` 确认没有意外静态链接 `AYGSHELL.dll`、`IMAGING.dll`、`MSVCR90.dll` 或 `MFC90U.dll`。

### 2.2 替换新版 EXE / DLL 后行为没变（或覆盖文件失败）
- **原因**：WM6 点击右上角 `X` 常触发 **Smart Minimize**（进程仍在后台存活），且 WinCE 内核会系统级缓存已加载的 DLL。
- **解法**：从菜单执行 `退出`（或在设备任务管理器彻底结束 `WMSSTV.exe`），再部署新文件；测试插件 DLL 变更时如怀疑旧 DLL 驻留，重启设备或模拟器后部署到新的隔离目录。

### 2.3 WM5 Standard (Smartphone) 按选图没反应、菜单只有 `"Dummy"` 或按钮溢出
- **选图没反应**：WM5 Standard（及部分精简 CE5）系统盘不存在 `\Windows\commdlg.dll`，不能依赖 `GetOpenFileNameW`。`WMSSTV` 已自动回退至内置 [file_picker.cpp](../src/ui/file_picker.cpp)（方向键浏览 `\My Documents` 与 `\Storage Card`）。
- **菜单只有 `"Dummy"`**：确认 `InitInstance` 末尾调用了 `UpdateMainMenuBar(0)`，不要把菜单初始化挂在旧电传模式的 `MM_WIM_OPEN` 回调上。
- **240×320 屏按钮溢出**：记住 Smartphone QVGA 是 **131 DPI** 而非 96 DPI；控制栏宽度阈值需按 DPI 缩放（`w < scale_dpi(260, dpi)` 切双排）。

### 2.4 加载大照片失败或程序突然退出
- 确认图片解码内存经由 `src/platform/large_alloc.cpp`（`>= 2 MiB` 走 `VirtualAlloc` 共享区），并检查保存目录所在卷（机身内存或 `\Storage Card`）是否至少剩余 **256 KiB** 可用空间。
- 复现问题时可加 `--diag-log` 启动 `WMSSTV.exe`，随后读取 `\Temp\wmsstv-debug.log`（最多 128 KiB）查看崩溃前精确事件序列。

---

## 3. WMDC / RAPI 1 自动化脚本与 CAB 安装问题

### 3.1 RAPI 1 连接失败、超时或报 `0x8007007E`
- **基本原则**：所有设备门脚本必须使用 **32 位 SysWOW64 PowerShell** 调用 `rapi.dll`（64 位进程无法加载 32 位 RAPI COM 组件），且**不要擅自杀掉或重启用户已连接的 WMDC 服务**。
- **`CeRapiInitEx()` 事件所有权红线**：调用 `CeRapiInitEx` 时只需填写 `RAPIINIT.cbSize`，等待 API 写回的 `heRapiInit` 句柄；绝不可自己 `CreateEvent` 当输入或擅自 `CloseHandle(heRapiInit)`，否则会导致 `RapiMgr` / `WcesComm` 报 `0xC0000008`（无效句柄）崩溃。
- **报 `0x8007007E`（找不到指定模块）**：即使 WMDC 界面显示已连接，旧版 WMDC 安装器写入的 5 个 RAPI COM 注册表项（`rapi.dll`、`rapistub.dll`、`rapiproxystub.dll`、`wcescommproxy.dll`）可能含未展开字面量 `%windir%\system32\...`。现代 Windows 32 位 COM 加载器不会展开它，需将 Registry32/Registry64 下对应值规范化为绝对路径（参考 Positron 的 `repair_wmdc_rapi.bat` 排查思路）。
- **首次启动“未知程序”弹窗**：新二进制首次通过 `CeCreateProcess` 运行时，未解锁签名的 WM 设备可能弹出安全警示，需在设备屏幕上点选“是”确认后等待脚本继续。

### 3.2 CAB 安装后找不到快捷方式或升级丢配置
- **快捷方式位置**：Pocket PC 在 `\Windows\Start Menu\Programs\WMSSTV.lnk`（`CSIDL_PROGRAMS`），WM5 Standard 在 `\Windows\Start Menu\WMSSTV.lnk`（`CSIDL_STARTMENU`），中文 ROM 对应系统本地化“开始菜单”目录。
- **升级覆盖问题**：`wmsstv.ini` 与 `SavedSSTV\` 均为运行期生成，不在 `packaging/wmsstv.inf` 拷贝列表中；`test_cab_wm.ps1` 已自动验证覆盖安装 CAB 不会抹掉用户配置和历史图片。

---

## 4. 电台音频与 SSTV 收发实操故障

### 4.1 瀑布图有信号但无法自动锁定 VIS
1. **检查频偏**：观察瀑布图顶部彩色标尺线——校准头应精准落在 **`1900 Hz`（绿线）**，同步脉冲落在 **`1200 Hz`（黄线）**。若整体偏移超过 ±30 Hz，微调短波电台 USB 频率（或调整菜单中的频率偏移微调）。
2. **检查音量削波**：瀑布图右侧 Peak 条若持续亮红 **`CLIP`**，说明麦克风/线路输入过载导致高次谐波破坏鉴频；立即调低电台音量或麦克风增益至 50%–75%。
3. **手动强制模式**：弱信号淹没校准头时，直接将底部模式下拉从 `Auto (VIS)` 切换为目标模式（如 `PD120` 或 `Robot 36`），软件会跳过 VIS 直接锁行同步出图。

### 4.2 解码出的图像整体斜倾（Slant）
- 先确认已接收至少 10–15 行（Auto Slant 需要累计多行同步脉冲做稳健斜率回归）；
- 某些老化掌机声卡实际采样率偏差超过 ±1.0%（±10,000 ppm）时，可在 `SSTV → 斜率微调` 中手动叠加固定 `±ppm` 基准值，修改会自动持久化到 `wmsstv.ini` 供下次复用。

### 4.3 切换 SSTV 与 Digi 模式后无声音或无瀑布图
- 切工作区前需等待发射完全结束；若休眠唤醒后无输入信号，点击 `停止` 再点 `接收`（或切一次工作区）即可触发 `audio_engine` 彻底关闭重开 `waveIn`。
