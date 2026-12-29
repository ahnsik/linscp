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
    install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
endif()

# ---------------------------------------------------------------------------
# Packaging (Linux): `cpack -G DEB` in the build directory -> linscp_<ver>_<arch>.deb
# Normally run through packaging/linux/make-package.sh.
if(UNIX AND NOT APPLE)
    set(LINSCP_MAINTAINER "LinSCP Maintainers <linscp@example.invalid>" CACHE STRING
        "Maintainer field of the .deb package (Name <email>)")
    set(CPACK_PACKAGE_NAME "linscp")
    set(CPACK_PACKAGE_VENDOR "LinSCP")
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "SFTP/SCP file transfer client with local and SSH terminals")
    set(CPACK_PACKAGE_DESCRIPTION
        "LinSCP is a two-pane SFTP/SCP client (local files on the left, remote on the right)\n"
        "with an embedded local terminal and SSH terminal, transfer queue, drag and drop,\n"
        "permissions editor and built-in text editor. Built with Qt 6, libssh2 and libvterm.")
    set(CPACK_PACKAGING_INSTALL_PREFIX "/usr")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${LINSCP_MAINTAINER}")
    set(CPACK_DEBIAN_PACKAGE_SECTION "net")
    set(CPACK_DEBIAN_PACKAGE_PRIORITY "optional")
    set(CPACK_DEBIAN_PACKAGE_HOMEPAGE "https://example.invalid/linscp")
    # Library dependencies (Qt, libssh2, libvterm, OpenSSL ...) are computed by dpkg-shlibdeps.
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # Loaded at run time as plugins, so dpkg-shlibdeps cannot see them:
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "qt6-qpa-plugins")
    set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "openssh-client")
    include(CPack)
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
