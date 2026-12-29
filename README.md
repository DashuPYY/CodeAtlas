# CodeLabe
零侵入空间代码导图
# CodeLabe（星盘）

> 面向全栈与 C++ 开发者的**本地优先代码第二大脑** —— 将源码 AST 图谱、Git 演进追踪、纯本地 Markdown 知识库与空间思维导图融为一体。

**CodeLabe**（*Code* + *Astrolabe*）旨在解决软件工程中“代码、Git 历史与架构知识长期割裂”的痛点：不侵入你的源码仓库，自动映射出可交互的代码架构导图，把踩坑记录、跨端协议与重构决策直接锚定到具体类与函数上，并在代码发生实质变动时自动提醒文档同步。

---

## 核心特性

* **零侵入空间代码导图（Semantic Zooming）**
  * 基于 `Tree-sitter` 毫秒级增量解析与 `Qt 6 QGraphicsView` 矢量画布，支持**架构层（子系统聚类）→ 模块层（核心枢纽类）→ 类/函数层**分级下钻。
  * 原文件留在仓库原位，支持按业务链路创建跨目录“逻辑主题引用”、图文卡片与自定义关系连线（实线表示静态硬调用，虚线表示 AI/人工推导的隐式业务流）。
  * 按 `Space` 侧边快速预览代码与 Markdown 笔记，按 `A` 呼出极坐标圆盘快捷菜单。
* **Git 驱动的文档防过期（Doc-Drift）与演化分析**
  * 内置 `libgit2` 直接读取仓库提交历史，通过 AST 语义锚点（`qualified_name` + 去注释 `body_hash`）绑定笔记与代码——行号偏移不断链，函数体发生实质改动自动亮黄灯提醒。
  * 自动计算文件修改热点（Churn）与跨模块**时间耦合（Temporal Coupling）**，提前暴露隐性架构依赖。
* **本地优先双层存储**
  * 知识库笔记本体始终保存为纯本地 `.md` 文件（兼容 Obsidian 等外部编辑器），通过 `code://` 伪协议链接至代码符号。
  * 图谱缓存、画布坐标与全局全文索引存于本地 SQLite（WAL 模式 + FTS5 毫秒级检索），每日自动留存本地备份。
* **本机 MCP Server（反向赋能 AI 编程助手）**
  * 仅监听 `127.0.0.1` 回环地址，支持 **关闭 / 只读 / 可读写** 三档权限控制。
  * 向 Cursor、Claude Code 等客户端暴露精炼的架构子图、变更影响面（`impact`）与个人踩坑笔记；所有 AI 写画布/写笔记操作均进入 `QUndoStack` 支持一键撤销。
* **研发四视图与“案头”排错收集箱**
  * 提供多仓库**卡片、列表、看板、甘特图时间轴**（直接关联 Git Branch / Tag，依赖冲突自动标红）。
  * 全局快捷键呼出“案头”暂存崩溃堆栈、ASan 报告与截图，修完 Bug 后结合 Git Diff 一键整理为排错复盘卡并钉在对应类节点旁。

---

## 技术栈

| 层次 | 选型 |
| :--- | :--- |
| **语言与界面** | C++20 · Qt 6 Widgets (`QGraphicsView` / `QWidget`) |
| **语法与语义分析** | Tree-sitter (`cpp` / `cmake`) · `clangd` (按需 LSP 精确语义) |
| **版本追踪与监听** | `libgit2` · `efsw` (跨平台递归文件监听) |
| **存储与检索** | SQLite 3 (WAL + FTS5) · `SQLiteCpp` · 纯本地 Markdown Vault |
| **构建与依赖** | CMake 3.24+ · Ninja · `vcpkg` (Manifest Mode) · `CMakePresets` |
| **支持平台** | Windows 10/11 (MSVC x64) · macOS 13.3+ (Apple Silicon / Intel) |

---

## 快速构建

### 前置环境
1. 安装 **Qt 6.5+**（官方 SDK，仅需 Desktop Widgets / Network / Concurrent 模块）并设置环境变量 `QT6_DIR`：
   * Windows 示例：`C:\Qt\6.8.2\msvc2022_64`
   * macOS 示例：`/Users/<you>/Qt/6.8.2/macos`
2. 安装 **vcpkg** 并设置环境变量 `VCPKG_ROOT`。
3. 确保已安装 `cmake`（>= 3.24）与 `ninja`。

### 1. 桌面端完整源码编译（C++20 + Qt 6，位于 `desktop/` 目录）

```bash
cd desktop

# Windows (在 Visual Studio Developer PowerShell / x64 Native Tools 中执行)
cmake --preset win-debug
cmake --build --preset win-debug
ctest --preset win-debug

# macOS (Apple Silicon / Intel)
cmake --preset mac-debug
cmake --build --preset mac-debug
ctest --preset mac-debug
```

目录结构概览：
* `desktop/src/core/` — 纯 C++20 领域模型与线程安全 `EventBus`（零 Qt 依赖）
* `desktop/src/storage/` — SQLite WAL+FTS5 (`Database`, `GraphDao`) 与纯本地 Markdown `VaultManager`
* `desktop/src/engine/` — `TreeSitterParser`、`GitTracker` (`libgit2`)、`ClangdClient`、`ClusterEngine`、`FileWatcher` (`efsw`)
* `desktop/src/mcp/` — 仅监听 `127.0.0.1` 的本地 MCP Server 与 `QUndoStack` 撤销命令
* `desktop/src/ui/` — Qt 6 Widgets 三栏主界面、`MindMapView` 矢量画布、源码预览、Markdown 编辑器、研发四视图与案头收集箱
* `desktop/src/platform/` — Windows DWM / macOS NSWindow 沉浸式标题栏原生桥接
* `desktop/tests/` — Catch2 v3 核心引擎单元测试

### 2. 在线交互式预览（Web 版，位于仓库根目录）

```bash
npm install
npm run dev
```

