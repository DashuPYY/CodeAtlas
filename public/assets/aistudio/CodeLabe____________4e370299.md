# CodeLabe（星盘）研发架构与实现规范

> **定位**：面向全栈与 C++ 开发者的**本地优先代码第二大脑** —— 将源码 AST 图谱、Git 演进追踪、纯本地 Markdown 知识库与空间思维导图融为一体。
> **核心哲学**：零侵入源码仓库，原文件留在硬盘原位；自动生成架构导图，通过语义级锚点将个人思考与代码强绑定，并在代码发生实质变动时自动提醒文档同步。

---

## 一、 核心技术栈与跨平台选型

| 层次 | 技术选型 | 说明 |
| :--- | :--- | :--- |
| **语言与标准** | C++20 | 开启 MSVC `/utf-8` 与 Clang `-Wall -Wextra` |
| **桌面界面** | Qt 6.5+ Widgets (`QGraphicsView` / `QWidget`) | 纯 C++ 零胶水直连；`QGraphicsView` 开启 BSP 树裁剪，不强开 macOS 已废弃的 OpenGL 视口 |
| **语法解析** | `Tree-sitter` (`cpp` / `cmake`) + `clangd` (按需 LSP) | 平时毫秒级增量建图，点进类时按需调用本机 `clangd` 补全精确继承链与虚函数重写 |
| **Git 与文件监听** | `libgit2` + `efsw` | 毫秒级 Diff / Commit 热点计算 / 跨平台递归目录监听 |
| **存储与检索** | SQLite 3 (WAL + FTS5) + `SQLiteCpp` + 纯本地 `.md` Vault | 图谱缓存与坐标进 SQLite，个人笔记本体保持为纯 Markdown |
| **AI 协议** | 本机 MCP Server (`127.0.0.1` HTTP/SSE JSON-RPC 2.0) | 三档权限（关闭 / 只读 / 可读写），所有写操作进 `QUndoStack` 支持回退 |
| **构建与依赖** | CMake 3.24+ · Ninja · `vcpkg` (Manifest Mode) · `CMakePresets` | Windows (`x64-windows` / MSVC) 与 macOS (`arm64-osx` / Clang) |

---

## 二、 通用工程目录结构

引擎层（`core` / `storage` / `engine`）严格保持**纯 C++20 化、零 `QWidget` 依赖**，便于后台线程解析与 Catch2 单元测试。

```text
CodeLabe/
├── CMakeLists.txt                  # 顶层构建脚本（双端编译参数、FetchContent、打包配置）
├── CMakePresets.json               # Windows(MSVC) 与 macOS(Clang) 一键配置预设
├── vcpkg.json                      # 第三方 C/C++ 库清单
├── cmake/
│   ├── CompilerWarnings.cmake      # MSVC(/W4 /utf-8) 与 Clang(-Wall -Wextra) 统一开关
│   ├── TreeSitterGrammars.cmake    # 通过 FetchContent 编译 tree-sitter-cpp / cmake 静态库
│   └── Deploy.cmake                # windeployqt / macdeployqt 自动拷贝动态库脚本
├── resources/
│   ├── icons/                      # SVG 矢量图标（双端高分屏无损缩放）
│   ├── themes/                     # light.qss / dark.qss 现代极简主题样式表
│   ├── sql/
│   │   └── schema_v1.sql           # 初始化建表与索引脚本（作为 Qt 资源内嵌）
│   └── platform/
│       ├── app.rc                  # Windows 图标与版本信息
│       └── Info.plist.in           # macOS Bundle 权限与高分屏声明
├── src/
│   ├── main.cpp                    # 入口：初始化日志、SQLite、主题、单实例锁与主窗口
│   ├── core/                       # [纯 C++20] 领域模型与事件总线
│   │   ├── Models.h                # Project / Symbol / CanvasNode / NoteAnchor 等结构体
│   │   └── EventBus.h              # 引擎层向 UI 层推送增量更新的线程安全信号桥
│   ├── storage/                    # [纯 C++20] SQLiteCpp 封装与 Markdown 知识库管理
│   │   ├── Database.h/.cpp         # 连接池、WAL 模式、每日自动本地备份（保留 7 份）
│   │   ├── GraphDao.h/.cpp         # 符号、边、画布节点、FTS5 全文检索读写
│   │   └── VaultManager.h/.cpp     # 纯本地 .md 文件扫描、code:// 锚点提取与双向同步
│   ├── engine/                     # [纯 C++20] 代码分析与追踪引擎（跑在后台线程池）
│   │   ├── TreeSitterParser.h/.cpp # C++ / CMake 语法树解析，提取类、函数、签名与 body_hash
│   │   ├── GitTracker.h/.cpp       # libgit2 封装：Diff 对比、文档过期检测、时间耦合统计
│   │   ├── ClangdClient.h/.cpp     # 按需拉起本机 clangd 子进程（LSP JSON-RPC）
│   │   ├── ClusterEngine.h/.cpp    # Leiden 模块聚类与 God Nodes 度中心性计算
│   │   └── FileWatcher.h/.cpp      # efsw 跨平台递归目录监听（带防抖合并队列）
│   ├── mcp/                        # 本机 MCP Server（仅绑定 127.0.0.1）
│   │   ├── McpServer.h/.cpp        # HTTP/SSE JSON-RPC 2.0，三档权限控制
│   │   └── UndoCommands.h/.cpp     # 所有 AI 写画布/笔记操作封装为 QUndoCommand 支持回退
│   ├── ui/                         # [Qt 6 Widgets] 桌面界面层
│   │   ├── MainWindow.h/.cpp       # 三联框架 + 顶部模式切换（代码导图 / 四视图 / 案头）
│   │   ├── canvas/                 # 思维导图核心画布
│   │   │   ├── MindMapView.h/.cpp  # QGraphicsView（含 macOS 双指捏合手势与语义缩放）
│   │   │   ├── MindNodeItem.h/.cpp # 自绘圆角节点、过期黄灯角标、成员展开折叠
│   │   │   ├── BundledEdgeItem.h   # 聚合贝塞尔曲线（实线硬调用 / 虚线 AI 推导）
│   │   │   └── RadialMenu.h/.cpp   # 按 A 键呼出的无边框极坐标圆盘菜单
│   │   ├── inspector/              # 右侧面板（按 Space 一键切换）
│   │   │   ├── CodePreviewer.h     # 带语法高亮的轻量只读代码定位器 + 一键唤起外部 IDE
│   │   │   └── MarkdownEditor.h    # 支持 code:// 符号跳转与粘贴截图的笔记编辑器
│   │   ├── pm/                     # 项目管理四视图
│   │   │   ├── ProjectCardsView.h  # 多仓库卡片（活跃度、过期笔记数、阶段进度）
│   │   │   ├── KanbanBoardView.h   # 拖拽看板
│   │   │   └── GanttTimelineView.h # 甘特图时间轴（关联 Git Tag/Branch，依赖冲突标红）
│   │   └── inbox/
│   │       └── InboxDialog.h/.cpp  # 全局快捷键呼出的“案头”排错收集箱
│   └── platform/                   # Windows / macOS 平台原生差异桥接
│       ├── NativeWindow.h          # 统一接口（暗色标题栏、定位文件、文件 inode 获取）
│       ├── NativeWindow_win.cpp    # Win32 DwmSetWindowAttribute / GetFileInformationByHandle
│       └── NativeWindow_mac.mm     # Objective-C++：NSWindow 外观适配 / stat() inode
└── tests/                          # Catch2 单元测试（Parser、Git 过期检测与 DAO）
```

---

## 三、 构建配置与第三方库集成

### 1. `vcpkg.json`

```json
{
  "$schema": "https://raw.githubusercontent.com/microsoft/vcpkg-tool/main/docs/vcpkg.schema.json",
  "name": "codelabe",
  "version-string": "0.1.0",
  "dependencies": [
    "libgit2",
    "tree-sitter",
    {
      "name": "sqlite3",
      "features": ["fts5"]
    },
    "sqlitecpp",
    "efsw",
    "nlohmann-json",
    "spdlog"
  ]
}
```

### 2. `CMakePresets.json`

```json
{
  "version": 6,
  "configurePresets": [
    {
      "name": "base",
      "hidden": true,
      "generator": "Ninja",
      "binaryDir": "${sourceDir}/build/${presetName}",
      "cacheVariables": {
        "CMAKE_TOOLCHAIN_FILE": "$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake",
        "CMAKE_PREFIX_PATH": "$env{QT6_DIR}",
        "CMAKE_EXPORT_COMPILE_COMMANDS": "ON"
      }
    },
    {
      "name": "win-debug",
      "inherits": "base",
      "condition": { "type": "equals", "lhs": "${hostSystemName}", "rhs": "Windows" },
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "VCPKG_TARGET_TRIPLET": "x64-windows"
      }
    },
    {
      "name": "mac-debug",
      "inherits": "base",
      "condition": { "type": "equals", "lhs": "${hostSystemName}", "rhs": "Darwin" },
      "cacheVariables": {
        "CMAKE_BUILD_TYPE": "Debug",
        "CMAKE_OSX_DEPLOYMENT_TARGET": "13.3",
        "VCPKG_TARGET_TRIPLET": "arm64-osx"
      }
    }
  ]
}
```

### 3. `cmake/TreeSitterGrammars.cmake`

```cmake
include(FetchContent)

FetchContent_Declare(
    ts_cpp
    GIT_REPOSITORY https://github.com/tree-sitter/tree-sitter-cpp.git
    GIT_TAG        v0.23.4
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(ts_cpp)

add_library(tree_sitter_cpp STATIC
    ${ts_cpp_SOURCE_DIR}/src/parser.c
    ${ts_cpp_SOURCE_DIR}/src/scanner.c
)
target_include_directories(tree_sitter_cpp PUBLIC ${ts_cpp_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(tree_sitter_cpp PRIVATE /W0)
else()
    target_compile_options(tree_sitter_cpp PRIVATE -w)
endif()

FetchContent_Declare(
    ts_cmake
    GIT_REPOSITORY https://github.com/uyha/tree-sitter-cmake.git
    GIT_TAG        v0.6.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(ts_cmake)

add_library(tree_sitter_cmake STATIC
    ${ts_cmake_SOURCE_DIR}/src/parser.c
    ${ts_cmake_SOURCE_DIR}/src/scanner.c
)
target_include_directories(tree_sitter_cmake PUBLIC ${ts_cmake_SOURCE_DIR}/src)
if(MSVC)
    target_compile_options(tree_sitter_cmake PRIVATE /W0)
else()
    target_compile_options(tree_sitter_cmake PRIVATE -w)
endif()
```

### 4. `CMakeLists.txt`

```cmake
cmake_minimum_required(VERSION 3.24)
project(CodeLabe VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network Concurrent)
qt_standard_project_setup()

find_package(unofficial-libgit2 CONFIG REQUIRED)
find_package(unofficial-tree-sitter CONFIG REQUIRED)
find_package(SQLiteCpp CONFIG REQUIRED)
find_package(efsw CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

include(cmake/TreeSitterGrammars.cmake)

add_library(codelabe_core STATIC
    src/storage/Database.cpp
    src/storage/GraphDao.cpp
    src/storage/VaultManager.cpp
    src/engine/TreeSitterParser.cpp
    src/engine/GitTracker.cpp
    src/engine/ClangdClient.cpp
    src/engine/FileWatcher.cpp
)
target_include_directories(codelabe_core PUBLIC src)
target_link_libraries(codelabe_core PUBLIC
    Qt6::Core
    Qt6::Concurrent
    unofficial::libgit2::libgit2
    unofficial::tree-sitter::tree-sitter
    tree_sitter_cpp
    tree_sitter_cmake
    SQLiteCpp
    efsw::efsw
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)

set(PLATFORM_SOURCES "")
if(WIN32)
    list(APPEND PLATFORM_SOURCES
        src/platform/NativeWindow_win.cpp
        resources/platform/app.rc
    )
elseif(APPLE)
    list(APPEND PLATFORM_SOURCES
        src/platform/NativeWindow_mac.mm
    )
endif()

qt_add_executable(CodeLabe
    WIN32
    MACOSX_BUNDLE
    src/main.cpp
    src/mcp/McpServer.cpp
    src/ui/MainWindow.cpp
    src/ui/canvas/MindMapView.cpp
    src/ui/canvas/MindNodeItem.cpp
    src/ui/canvas/RadialMenu.cpp
    ${PLATFORM_SOURCES}
)

target_link_libraries(CodeLabe PRIVATE
    codelabe_core
    Qt6::Widgets
    Qt6::Network
)

if(MSVC)
    target_compile_options(codelabe_core PUBLIC /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN)
    target_compile_options(CodeLabe PRIVATE /utf-8)
    target_link_libraries(CodeLabe PRIVATE dwmapi)
elseif(APPLE)
    set_target_properties(CodeLabe PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/resources/platform/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "CodeLabe"
        MACOSX_BUNDLE_GUI_IDENTIFIER "dev.personal.codelabe"
    )
    target_link_libraries(CodeLabe PRIVATE "-framework Cocoa")
endif()
```

---

## 四、 SQLite 核心表结构（`resources/sql/schema_v1.sql`）

打开连接时必须先执行：
```sql
PRAGMA journal_mode = WAL;
PRAGMA synchronous  = NORMAL;
PRAGMA foreign_keys = ON;
PRAGMA temp_store   = MEMORY;
```

```sql
-- 1. 项目/代码仓库表
CREATE TABLE projects (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    name               TEXT NOT NULL,
    repo_root_path     TEXT NOT NULL UNIQUE,
    vault_subdir       TEXT,
    stage              TEXT DEFAULT '开发中',
    progress           INTEGER DEFAULT 0,
    color_hex          TEXT DEFAULT '#2563EB',
    last_indexed_oid   TEXT,
    created_at         INTEGER NOT NULL,
    updated_at         INTEGER NOT NULL
);

-- 2. 物理源码文件追踪表
CREATE TABLE source_files (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    rel_path           TEXT NOT NULL,
    language           TEXT,
    file_size          INTEGER DEFAULT 0,
    fs_inode           TEXT,
    content_hash       TEXT,
    git_blob_oid       TEXT,
    commit_churn       INTEGER DEFAULT 0,
    last_modified      INTEGER,
    UNIQUE(project_id, rel_path)
);

-- 3. AST 代码符号表（语义级锚点）
CREATE TABLE symbols (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    file_id            INTEGER NOT NULL REFERENCES source_files(id) ON DELETE CASCADE,
    parent_symbol_id   INTEGER REFERENCES symbols(id) ON DELETE CASCADE,
    qualified_name     TEXT NOT NULL,
    short_name         TEXT NOT NULL,
    kind               TEXT NOT NULL,
    signature          TEXT,
    start_line         INTEGER NOT NULL,
    end_line           INTEGER NOT NULL,
    body_hash          TEXT NOT NULL,
    cluster_id         INTEGER DEFAULT 0,
    in_degree          INTEGER DEFAULT 0,
    out_degree         INTEGER DEFAULT 0
);
CREATE INDEX idx_symbols_lookup ON symbols(project_id, qualified_name);
CREATE INDEX idx_symbols_file   ON symbols(file_id);

-- 4. 符号依赖与关系边表
CREATE TABLE symbol_edges (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    src_symbol_id      INTEGER NOT NULL REFERENCES symbols(id) ON DELETE CASCADE,
    dst_symbol_id      INTEGER NOT NULL REFERENCES symbols(id) ON DELETE CASCADE,
    edge_kind          TEXT NOT NULL,
    confidence         TEXT NOT NULL DEFAULT 'EXTRACTED',
    label              TEXT,
    weight             REAL DEFAULT 1.0,
    UNIQUE(project_id, src_symbol_id, dst_symbol_id, edge_kind)
);
CREATE INDEX idx_edges_src ON symbol_edges(src_symbol_id);
CREATE INDEX idx_edges_dst ON symbol_edges(dst_symbol_id);

-- 5. 空间画布节点表
CREATE TABLE canvas_nodes (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    board_name         TEXT NOT NULL DEFAULT 'main',
    parent_node_id     INTEGER REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    node_type          TEXT NOT NULL,
    title              TEXT NOT NULL,
    target_file_id     INTEGER REFERENCES source_files(id) ON DELETE SET NULL,
    target_symbol_id   INTEGER REFERENCES symbols(id) ON DELETE SET NULL,
    note_id            INTEGER REFERENCES notes(id) ON DELETE SET NULL,
    asset_rel_path     TEXT,
    sticky_note        TEXT,
    color_hex          TEXT,
    pos_x              REAL DEFAULT 0.0,
    pos_y              REAL DEFAULT 0.0,
    is_pinned          INTEGER DEFAULT 0,
    is_collapsed       INTEGER DEFAULT 0
);
CREATE INDEX idx_canvas_board ON canvas_nodes(project_id, board_name);

-- 6. 画布自由关系连线表
CREATE TABLE canvas_links (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    board_name         TEXT NOT NULL DEFAULT 'main',
    src_node_id        INTEGER NOT NULL REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    dst_node_id        INTEGER NOT NULL REFERENCES canvas_nodes(id) ON DELETE CASCADE,
    label              TEXT,
    color_hex          TEXT DEFAULT '#64748B',
    is_dashed          INTEGER DEFAULT 1
);

-- 7. 纯本地 Markdown 笔记元数据表
CREATE TABLE notes (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER REFERENCES projects(id) ON DELETE SET NULL,
    md_rel_path        TEXT NOT NULL UNIQUE,
    title              TEXT NOT NULL,
    tags_json          TEXT DEFAULT '[]',
    updated_at         INTEGER NOT NULL
);

-- 8. 笔记与代码符号锚点表（Git 文档过期检测）
CREATE TABLE note_anchors (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    note_id            INTEGER NOT NULL REFERENCES notes(id) ON DELETE CASCADE,
    symbol_id          INTEGER REFERENCES symbols(id) ON DELETE SET NULL,
    file_id            INTEGER REFERENCES source_files(id) ON DELETE SET NULL,
    anchored_qname     TEXT NOT NULL,
    anchored_commit    TEXT NOT NULL,
    anchored_body_hash TEXT NOT NULL,
    is_drifted         INTEGER DEFAULT 0,
    drift_summary      TEXT
);
CREATE INDEX idx_anchors_drift ON note_anchors(is_drifted);

-- 9. FTS5 全局全文检索表
CREATE VIRTUAL TABLE search_fts USING fts5(
    entity_type,
    entity_id UNINDEXED,
    project_id UNINDEXED,
    title,
    body,
    tokenize = 'unicode61'
);

-- 10. 研发任务与里程碑表
CREATE TABLE tasks (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    project_id         INTEGER NOT NULL REFERENCES projects(id) ON DELETE CASCADE,
    parent_task_id     INTEGER REFERENCES tasks(id) ON DELETE CASCADE,
    title              TEXT NOT NULL,
    status             TEXT NOT NULL DEFAULT 'TODO',
    progress           INTEGER DEFAULT 0,
    start_date         TEXT,
    due_date           TEXT,
    git_branch         TEXT,
    git_tag            TEXT,
    sort_order         INTEGER DEFAULT 0
);

-- 11. 甘特图任务前后依赖表
CREATE TABLE task_dependencies (
    predecessor_id     INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    successor_id       INTEGER NOT NULL REFERENCES tasks(id) ON DELETE CASCADE,
    dep_type           TEXT DEFAULT 'FS',
    lag_days           INTEGER DEFAULT 0,
    PRIMARY KEY (predecessor_id, successor_id)
);

-- 12. 案头排错收集箱表
CREATE TABLE inbox_items (
    id                 INTEGER PRIMARY KEY AUTOINCREMENT,
    item_type          TEXT NOT NULL,
    title              TEXT,
    content            TEXT,
    asset_rel_path     TEXT,
    suggested_proj_id  INTEGER REFERENCES projects(id) ON DELETE SET NULL,
    is_archived        INTEGER DEFAULT 0,
    created_at         INTEGER NOT NULL
);
```

---

## 五、 分阶段实现指令（可直接喂给 AI 执行）

### Phase 1：骨架与核心闭环（MVP）
1. **工程初始化**：创建 `vcpkg.json`、`CMakePresets.json`、`CMakeLists.txt` 及目录结构，确保 Windows/macOS 空窗口编译通过。
2. **存储层 (`src/storage/`)**：实现 `Database`（WAL 模式 + 自动执行 `schema_v1.sql` + 每日备份保留 7 份）与 `GraphDao`（批量事务写入 `source_files`、`symbols`、`symbol_edges`）。
3. **AST 解析器 (`src/engine/TreeSitterParser`)**：使用 `tree-sitter-cpp` 提取命名空间、类、结构体、函数/方法，生成 `qualified_name` 与去空白/去注释后的 `body_hash`。
4. **Git 追踪器 (`src/engine/GitTracker`)**：使用 `libgit2` 读取 `HEAD` Commit OID，检测文件变更，重算相关符号 `body_hash` 并更新 `note_anchors.is_drifted` 标黄状态。
5. **UI 主框架 (`src/ui/`)**：实现三联主界面（左侧项目/主题树 + 中间 `QGraphicsView` 思维导图画布 + 右侧按 `Space` 切换的代码/Markdown 预览面板）。

### Phase 2：AI 赋能与深度语义
1. **语义增强**：实现 `ClusterEngine` 子系统聚类与 `God Nodes` 计算；按需通过 `ClangdClient` 拉取精确继承链与调用关系。
2. **本机 MCP Server (`src/mcp/`)**：仅监听 `127.0.0.1`，暴露 `explore_architecture`、`get_symbol_impact`、`query_personal_notes`、`upsert_review_card` 等精炼工具，所有写操作走 `QUndoStack`。
3. **快捷交互与案头**：实现按 `A` 键呼出的无边框极坐标圆盘菜单（`RadialMenu`）与全局快捷键呼出的 `InboxDialog` 排错收集箱。

### Phase 3：全栈研发控制台
1. **项目管理四视图**：实现 `ProjectCardsView`、列表、`KanbanBoardView` 与带依赖冲突标红的 `GanttTimelineView`（关联 Git Branch/Tag）。
2. **演化热力图**：统计近 90 天 `commit_churn` 与跨文件 `TEMPORAL_COUPLE` 时间耦合连线。
3. **跨端契约桥接**：引入前端 TS/QML Grammar，支持拉通“前端交互 → 协议/IPC → C++ 后端 Handler”的跨端链路卡片。