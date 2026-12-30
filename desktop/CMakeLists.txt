cmake_minimum_required(VERSION 3.24)
project(CodeLabe VERSION 0.1.0 LANGUAGES C CXX)

if(APPLE)
    enable_language(OBJCXX)
endif()

option(CODELABE_BUILD_TESTS "Build Catch2 unit tests" ON)
option(CODELABE_USE_QLEMENTINE "Use oclero/qlementine modern Qt 6 QStyle engine" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Svg Network Concurrent)
qt_standard_project_setup()

find_package(unofficial-libgit2 CONFIG REQUIRED)
find_package(unofficial-tree-sitter CONFIG REQUIRED)
find_package(SQLiteCpp CONFIG REQUIRED)
find_package(efsw CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(spdlog CONFIG REQUIRED)

include(cmake/CompilerWarnings.cmake)
include(cmake/TreeSitterGrammars.cmake)
include(cmake/Qlementine.cmake)
include(cmake/Deploy.cmake)

# Pure C++20 engine/storage library (zero QWidget dependency)
add_library(codelabe_core STATIC
    src/storage/Database.cpp
    src/storage/GraphDao.cpp
    src/storage/VaultManager.cpp
    src/engine/TreeSitterParser.cpp
    src/engine/GitTracker.cpp
    src/engine/ClangdClient.cpp
    src/engine/ClusterEngine.cpp
    src/engine/FileWatcher.cpp
    src/engine/ReleaseChecklistEngine.cpp
)
target_include_directories(codelabe_core PUBLIC src)
target_link_libraries(codelabe_core PUBLIC
    unofficial::libgit2::libgit2
    unofficial::tree-sitter::tree-sitter
    tree_sitter_cpp
    tree_sitter_cmake
    SQLiteCpp
    efsw::efsw
    nlohmann_json::nlohmann_json
    spdlog::spdlog
)
codelabe_apply_warnings(codelabe_core)

if(MSVC)
    target_compile_options(codelabe_core PUBLIC /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN)
endif()

# Platform native bridge sources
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
else()
    list(APPEND PLATFORM_SOURCES
        src/platform/NativeWindow_stub.cpp
    )
endif()

qt_add_executable(CodeLabe
    WIN32
    MACOSX_BUNDLE
    src/main.cpp
    src/mcp/McpServer.cpp
    src/mcp/UndoCommands.cpp
    src/ui/MainWindow.cpp
    src/ui/theme/ThemeEngine.cpp
    src/ui/canvas/MindMapView.cpp
    src/ui/canvas/MindNodeItem.cpp
    src/ui/canvas/BundledEdgeItem.cpp
    src/ui/canvas/RadialMenu.cpp
    src/ui/inspector/CodePreviewer.cpp
    src/ui/inspector/DocDiffView.cpp
    src/ui/inspector/MarkdownEditor.cpp
    src/ui/pm/ProjectCardsView.cpp
    src/ui/pm/KanbanBoardView.cpp
    src/ui/pm/GanttTimelineView.cpp
    src/ui/pm/ActivityTimelineView.cpp
    src/ui/pm/ReleaseChecklistDialog.cpp
    src/ui/inbox/InboxDialog.cpp
    ${PLATFORM_SOURCES}
)

qt_add_resources(CodeLabe "codelabe_resources"
    PREFIX "/"
    FILES
        resources/sql/schema_v1.sql
        resources/themes/light.qss
        resources/themes/dark.qss
        resources/themes/qlementine_light.json
        resources/themes/qlementine_dark.json
        resources/icons/codelabe.svg
        resources/icons/mindmap.svg
        resources/icons/projects.svg
        resources/icons/folder_scan.svg
        resources/icons/layout.svg
        resources/icons/checklist.svg
        resources/icons/inbox.svg
        resources/icons/sidebar_right.svg
        resources/icons/undo.svg
        resources/icons/redo.svg
        resources/icons/sun.svg
        resources/icons/moon.svg
)

target_link_libraries(CodeLabe PRIVATE
    codelabe_core
    Qt6::Widgets
    Qt6::Svg
    Qt6::Network
    Qt6::Concurrent
)
codelabe_setup_qlementine(CodeLabe)
codelabe_apply_warnings(CodeLabe)

if(MSVC)
    target_link_libraries(CodeLabe PRIVATE dwmapi)
elseif(APPLE)
    set_target_properties(CodeLabe PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/resources/platform/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME "CodeLabe"
        MACOSX_BUNDLE_GUI_IDENTIFIER "dev.personal.codelabe"
    )
    target_link_libraries(CodeLabe PRIVATE "-framework Cocoa")
endif()

codelabe_configure_deploy(CodeLabe)

if(CODELABE_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
