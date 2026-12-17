# WMSSTV 文档索引

本目录保存面向使用者、贡献者以及其他 Windows Mobile / Windows CE 5.x 原生 C/C++ 项目的长期工程参考文档。所有结论均以真实源码、`dumpbin` 产物检查、宿主机回归测试及 WM6 Professional / WM5 Standard 实机与模拟器验证为准。

## 按任务选择文档

| 我想做什么 | 阅读 |
| --- | --- |
| 了解项目定位、功能与快速开始 | [README.md](../README.md) / [README.en.md](../README.en.md) |
| 理解整体分层架构、线程并发模型与模块边界 | [ARCHITECTURE.md](ARCHITECTURE.md) |
| **借鉴 WM6 Pro / WM5 Standard / 纯 CE5 通用工程实践** | [WM_CE_PLATFORM_GUIDE.md](WM_CE_PLATFORM_GUIDE.md) |
| 深入无锁音频引擎、纯定点 SSTV 算法与多 ISA/VFP 插件 ABI | [DSP_AND_PLUGINS.md](DSP_AND_PLUGINS.md) |
| 配置 VS2008 / WM6 SDK / CeGCC 工具链、编译与 CAB 打包 | [BUILDING.md](BUILDING.md) |
| 运行宿主机回归测试、RAPI 1 真机/模拟器自动化门禁 | [TESTING.md](TESTING.md) |
| **查看首次真实 ARMv7 硬件（Unitech PA692 / TI AM3715 / WM6.5）图文实测报告** | [FIRST_HARDWARE_TEST_AM3715.md](FIRST_HARDWARE_TEST_AM3715.md) |
| **查看真实 ARMv6Z 硬件（华为 EC T820 / Samsung S3C6410 / WM6.1）5 后端图文实测报告** | [HARDWARE_TEST_S3C6410.md](HARDWARE_TEST_S3C6410.md) |
| **查看真实 ARMv6 无 VFP 硬件（Opticon H-21 / Qualcomm MSM7225 / 英文 WM6.5 VGA）实测与三机对比** | [HARDWARE_TEST_OPTICON_H21.md](HARDWARE_TEST_OPTICON_H21.md) |
| **查看真实 ARMv5TEJ 硬件（华为 C8300 / 海思 K3 / WM6.5.3 HVGA）实测与四机全栈矩阵** | [HARDWARE_TEST_HUAWEI_C8300.md](HARDWARE_TEST_HUAWEI_C8300.md) |
| 排查编译、DLL 缓存、WM5 Standard 缺组件、RAPI 或音频故障 | [TROUBLESHOOTING.md](TROUBLESHOOTING.md) |
| 新增多语言 `.lang` 翻译包（零重编译扩展 i18n） | [I18N_GUIDE.md](I18N_GUIDE.md) |
| 查看上游 PocketDigi 1.0.12 原始代码审计与迁移清单 | [pocketdigi_audit.md](pocketdigi_audit.md) |
| 查看本机开发工具链路径探测记录 | [toolchain_detected.md](toolchain_detected.md) |
| 查看阶段发布说明草稿 | [RELEASE_NOTES_v1.0.md](RELEASE_NOTES_v1.0.md) |
| 查看面向 AI Agent 与贡献者的硬性红线契约 | [AGENTS.md](../AGENTS.md) |
| 核对 GPLv2 与第三方组件（PocketDigi / PicoSSTV / stb）许可 | [THIRD_PARTY_NOTICES.md](../THIRD_PARTY_NOTICES.md) |

## 文档职责划分

- **根 `README.md` / `README.en.md`**：项目简介、平台兼容矩阵、电台接线速查、快速构建命令与导航入口。
- **`AGENTS.md`**：硬性工程红线（VC++ 9.0 C++98/C89、`/SUBSYSTEM:WINDOWSCE,5.00`、零静态 `aygshell.lib`、32 MB Slot-0、64 KiB 栈、VFP `d0-d15` 等）。
- **`docs/ARCHITECTURE.md`**：稳定的模块边界、线程所有权、声卡半双工状态机与内存/ABI 契约。
- **`docs/WM_CE_PLATFORM_GUIDE.md`**：面向其他复古 WM/WinCE 项目的可复用平台适配指南（高 DPI、Smartphone 无 `commdlg.dll`、原子 INI、无 `CP_UTF8` i18n、电源锁与生命周期）。
- **`docs/DSP_AND_PLUGINS.md`**：实时音频与纯定点 SSTV 内核设计、跨编译器插件 ABI（MSVC + CeGCC）及 SEH 探测机制。
- **`docs/BUILDING.md` / `docs/TESTING.md` / `docs/TROUBLESHOOTING.md`**：可复现的构建、自动化门禁与故障定位手册。
- **`docs/I18N_GUIDE.md`**：多语言目录结构、外部 `.lang` 文件格式与翻译验收流程。

## 文档维护纪律

1. 所有 Markdown 文档必须使用 **UTF-8（无 BOM）** 编码，内部引用全部使用**相对路径**。
2. 文档中提到的函数名、结构体、CLI 参数、INI 键名与脚本选项必须与当前源码保持一致；发现架构或 ABI 变更时同步改写对应章节，不在文末堆砌流水账。
3. 提交前必须运行静态合规审计，确保源码红线、i18n 键集与文档相对链接全部通过：

```powershell
python scripts\audit_repo.py
```
