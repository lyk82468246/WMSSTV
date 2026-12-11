# 多语言本地化与扩展指南（I18N）

`WMSSTV` 内置 **简体中文 (`zh-CN`)** 与 **英文 (`en-US`)**，并设计为**零重编译可扩展架构**——社区翻译者无需安装 Visual Studio 2008，只需放置一个 UTF-8 `.lang` 文本文件即可为软件增加任意新语言（如日语、德语、俄语、法语、西班牙语等）。

---

## 1. 架构与加载优先级

实现位于 [src/common/i18n_keys.h](../src/common/i18n_keys.h) 与 [src/common/i18n.cpp](../src/common/i18n.cpp)：

1. **单一键源（X-Macro）**：所有 122 条 UI 文案的枚举 ID 与字符串键统一定义在 `src/common/i18n_keys.h`。
2. **内置单文件零依赖**：`resources/lang/en-US.lang`（`RCDATA 210`）与 `resources/lang/zh-CN.lang`（`RCDATA 211`）在编译期直接嵌入 `WMSSTV.exe`，即使单独拷贝一个 EXE 到掌机也能双语运行。
3. **外部扩展自动发现**：启动时自动扫描 `<exe_dir>\lang\*.lang`（基于 `GetModuleFileNameW`，不依赖 CWD），凡解析合法的语言文件会自动出现在 **`工具 → 语言 / Language`** 菜单中并支持**运行期实时热切换**（立即持久化到 `wmsstv.ini` 的 `[General] Language=...`）。
4. **三级安全回退**：`当前选定语言` → `内置 en-US` → `键名兜底`，部分漏翻的条目绝不会显示乱码或空白。
5. **纯 C UTF-8 → UTF-16 解码**：不依赖 WinCE 系统可能缺失的 `CP_UTF8` 码表；全部 UI 控件通过宽字符 `*W` API 与 `DEFAULT_CHARSET`（触发 WinCE FontLink）渲染。

---

## 2. 如何新增一门外部语言（无需编译）

1. 复制 [resources/lang/en-US.lang](../resources/lang/en-US.lang) 为 `<exe_dir>\lang\<BCP47代码>.lang`（例如 `ja-JP.lang`、`de-DE.lang`、`ru-RU.lang`）。
2. 使用 **UTF-8（推荐无 BOM，带 BOM 也可解析）** 编码编辑文件头的 `[meta]` 段：
   ```ini
   [meta]
   code = ja-JP
   name = 日本語 (ja-JP)
   langid = 0x0411
   ```
   - `code`：BCP-47 语言代码（与文件名一致，也会写入 `wmsstv.ini` 与 `--lang` 参数）；
   - `name`：显示在 `工具 → 语言 / Language` 菜单中的名称；
   - `langid`：可选的 Windows 主/子 `LANGID`（十六进制），当用户设为 `auto` 时用于匹配系统 ROM 语言。
3. 翻译 `[strings]` 下的所有 `key = value` 条目。**核心规则**：
   - 支持转义序列 `\n`（换行）与 `\t`（制表符）；
   - **严格保留所有 `printf` 格式化占位符的顺序与类型**（如 `%d`、`%s`、`%.1f`、`%u`），否则运行期格式化可能崩溃；
   - 兼顾 WM5 Standard 240×320 小屏宽度，底部按钮文字（`btn_rx`、`btn_tx`、`btn_stop`、`btn_load`、`btn_save`）尽量控制在 **2–4 个汉字或 4–6 个拉丁字母**以内。
4. 启动 `WMSSTV.exe`（或传 `--lang ja-JP`），在 `工具 → 语言 / Language` 中即可立即切换预览。

---

## 3. 开发者新增 UI 字符串与审计流程

若需要在源码中新增界面文案，按以下 4 步操作：
1. 在 `src/common/i18n_keys.h` 中增加一行 `WMSSTV_STR(ID_NAME, "string_key")`；
2. 同步在 `resources/lang/en-US.lang` 与 `resources/lang/zh-CN.lang` 中补齐对应翻译；
3. 在代码里调用 `wmsstv_i18n_w(WMSSTV_STR_ID_NAME)` 获取 `const wchar_t*`（格式化字符串走 `swprintf` / `_snwprintf`）；
4. 提交前务必执行：
   ```powershell
   python scripts\audit_repo.py
   ```
   脚本会自动比对 `i18n_keys.h`、`en-US.lang`、`zh-CN.lang` 的键集 100% 一致性以及全部 `printf` 占位符一致性。
