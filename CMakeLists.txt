cmake_minimum_required(VERSION 3.21)

project(LinSCP
    VERSION 0.1.0
    DESCRIPTION "SFTP / SCP client with dual file panes and built-in terminals"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(LINSCP_FETCH_DEPS  "Download and build libssh2 / libvterm from source when not found on the system" ON)
option(LINSCP_FORCE_FETCH "Always build libssh2 / libvterm from source (ignore system packages)" OFF)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Svg)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(Dependencies)   # provides linscp::ssh2 and linscp::vterm

set(LINSCP_SOURCES
    src/main.cpp
    src/core/FileEntry.h
    src/core/FileUtil.h          src/core/FileUtil.cpp
    src/core/PosixPath.h
    src/core/SiteStore.h         src/core/SiteStore.cpp
    src/ssh/Prompter.h
    src/ssh/SshConnection.h      src/ssh/SshConnection.cpp
    src/ssh/RemoteOps.h          src/ssh/RemoteOps.cpp
    src/ssh/RemoteWorker.h       src/ssh/RemoteWorker.cpp
    src/fs/FileSource.h
    src/fs/LocalFileSource.h     src/fs/LocalFileSource.cpp
    src/fs/RemoteFileSource.h    src/fs/RemoteFileSource.cpp
    src/fs/FileListModel.h       src/fs/FileListModel.cpp
    src/transfer/TransferTypes.h
    src/transfer/TransferWorker.h src/transfer/TransferWorker.cpp
    src/transfer/TransferQueue.h src/transfer/TransferQueue.cpp
    src/term/TerminalBackend.h
    src/term/LocalPty.h
    src/term/SshShellBackend.h   src/term/SshShellBackend.cpp
    src/term/VTermWidget.h       src/term/VTermWidget.cpp
    src/term/TerminalPanel.h     src/term/TerminalPanel.cpp
    src/ui/GuiPrompter.h         src/ui/GuiPrompter.cpp
    src/ui/FilePane.h            src/ui/FilePane.cpp
    src/ui/SessionWidget.h       src/ui/SessionWidget.cpp
    src/ui/MainWindow.h          src/ui/MainWindow.cpp
    src/ui/LoginDialog.h         src/ui/LoginDialog.cpp
    src/ui/PropertiesDialog.h    src/ui/PropertiesDialog.cpp
    src/ui/TextEditorDialog.h    src/ui/TextEditorDialog.cpp
    src/ui/TransferStatusWidget.h src/ui/TransferStatusWidget.cpp
    resources/linscp.qrc
)

if(WIN32)
    list(APPEND LINSCP_SOURCES src/term/LocalPty_win.cpp resources/linscp.rc)
else()
    list(APPEND LINSCP_SOURCES src/term/LocalPty_unix.cpp)
endif()

qt_add_executable(linscp WIN32 MACOSX_BUNDLE ${LINSCP_SOURCES})

target_include_directories(linscp PRIVATE src)
target_link_libraries(linscp PRIVATE Qt6::Widgets Qt6::Svg linscp::ssh2 linscp::vterm)
target_compile_definitions(linscp PRIVATE LINSCP_VERSION="${PROJECT_VERSION}")

if(WIN32)
    target_compile_definitions(linscp PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
    target_link_libraries(linscp PRIVATE ws2_32)
elseif(APPLE)
    set_target_properties(linscp PROPERTIES
        OUTPUT_NAME "LinSCP"
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.linscp.LinSCP"
        MACOSX_BUNDLE_BUNDLE_NAME "LinSCP"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}")
else()
    target_link_libraries(linscp PRIVATE util)   # forkpty()
endif()

if(MSVC)
    target_compile_options(linscp PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(linscp PRIVATE -Wall -Wextra)
endif()

include(GNUInstallDirs)
install(TARGETS linscp
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
    install(FILES packaging/linscp.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES resources/icons/app.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps RENAME linscp.svg)
endif()

# ---------------------------------------------------------------------------
# Optional integration test of the SSH / SFTP / transfer layer (needs a server):
#   cmake -DLINSCP_BUILD_TESTS=ON ...  then run linscp_itest (see tests/integration_test.cpp)
option(LINSCP_BUILD_TESTS "Build the SSH/SFTP integration test" OFF)
if(LINSCP_BUILD_TESTS)
    qt_add_executable(linscp_itest
        tests/integration_test.cpp
        src/core/SiteStore.cpp
        src/ssh/SshConnection.cpp
        src/ssh/RemoteOps.cpp
        src/transfer/TransferWorker.cpp src/transfer/TransferWorker.h)
    target_include_directories(linscp_itest PRIVATE src)
    target_link_libraries(linscp_itest PRIVATE Qt6::Core linscp::ssh2)
    target_compile_definitions(linscp_itest PRIVATE LINSCP_VERSION="${PROJECT_VERSION}")
    if(WIN32)
        target_compile_definitions(linscp_itest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE _WIN32_WINNT=0x0A00)
        target_link_libraries(linscp_itest PRIVATE ws2_32)
    endif()
    if(MSVC)
        target_compile_options(linscp_itest PRIVATE /utf-8)
    endif()
endif()
