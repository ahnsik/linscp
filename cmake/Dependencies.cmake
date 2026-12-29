# libvterm has no CMake build of its own: it is populated manually below.
if(POLICY CMP0169)
    cmake_policy(SET CMP0169 OLD)
endif()

# -----------------------------------------------------------------------------
#  Third-party dependencies
#    linscp::ssh2   -> libssh2 (>= 1.9)
#    linscp::vterm  -> libvterm (>= 0.2)
#
#  Lookup order: CMake config package (vcpkg / libssh2 >= 1.11) -> pkg-config
#  -> download & build from source (LINSCP_FETCH_DEPS=ON).
# -----------------------------------------------------------------------------
include(FetchContent)
find_package(PkgConfig QUIET)

# ============================== libssh2 ======================================
set(_LINSCP_SSH2_FOUND FALSE)

if(NOT LINSCP_FORCE_FETCH)
    find_package(libssh2 CONFIG QUIET)
    foreach(_t libssh2::libssh2 libssh2::libssh2_shared libssh2::libssh2_static Libssh2::libssh2)
        if(TARGET ${_t} AND NOT _LINSCP_SSH2_FOUND)
            add_library(linscp_ssh2 INTERFACE)
            target_link_libraries(linscp_ssh2 INTERFACE ${_t})
            set(_LINSCP_SSH2_FOUND TRUE)
            message(STATUS "LinSCP: libssh2 from CMake package (${_t})")
        endif()
    endforeach()

    if(NOT _LINSCP_SSH2_FOUND AND PKG_CONFIG_FOUND)
        pkg_check_modules(LIBSSH2 QUIET IMPORTED_TARGET libssh2>=1.9)
        if(LIBSSH2_FOUND)
            add_library(linscp_ssh2 INTERFACE)
            target_link_libraries(linscp_ssh2 INTERFACE PkgConfig::LIBSSH2)
            set(_LINSCP_SSH2_FOUND TRUE)
            message(STATUS "LinSCP: libssh2 ${LIBSSH2_VERSION} from pkg-config")
        endif()
    endif()
endif()

if(NOT _LINSCP_SSH2_FOUND)
    if(NOT LINSCP_FETCH_DEPS)
        message(FATAL_ERROR "libssh2 not found. Install it (apt: libssh2-1-dev, brew: libssh2, vcpkg: libssh2) "
                            "or configure with -DLINSCP_FETCH_DEPS=ON")
    endif()

    # Pick a crypto backend: OpenSSL when available, otherwise the OS-native one on Windows.
    find_package(OpenSSL QUIET)
    if(OpenSSL_FOUND)
        set(CRYPTO_BACKEND "OpenSSL" CACHE STRING "" FORCE)
    elseif(WIN32)
        set(CRYPTO_BACKEND "WinCNG" CACHE STRING "" FORCE)
        message(WARNING "LinSCP: OpenSSL not found - building libssh2 with WinCNG. "
                        "ed25519 keys are not supported by WinCNG; install OpenSSL (vcpkg) for full key support.")
    else()
        message(FATAL_ERROR "OpenSSL development files are required to build libssh2 from source.")
    endif()

    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    set(BUILD_STATIC_LIBS ON  CACHE BOOL "" FORCE)
    set(BUILD_EXAMPLES    OFF CACHE BOOL "" FORCE)
    set(BUILD_TESTING     OFF CACHE BOOL "" FORCE)
    set(ENABLE_ZLIB_COMPRESSION OFF CACHE BOOL "" FORCE)
    set(LIBSSH2_BUILD_DOCS OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(libssh2
        URL      https://github.com/libssh2/libssh2/releases/download/libssh2-1.11.1/libssh2-1.11.1.tar.gz
        URL_HASH SHA256=d9ec76cbe34db98eec3539fe2c899d26b0c837cb3eb466a56b0f109cabf658f7
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(libssh2)

    add_library(linscp_ssh2 INTERFACE)
    target_link_libraries(linscp_ssh2 INTERFACE libssh2_static)
    message(STATUS "LinSCP: libssh2 1.11.1 built from source (crypto: ${CRYPTO_BACKEND})")
endif()
add_library(linscp::ssh2 ALIAS linscp_ssh2)

# ============================== libvterm =====================================
set(_LINSCP_VTERM_FOUND FALSE)

if(NOT LINSCP_FORCE_FETCH AND PKG_CONFIG_FOUND)
    pkg_check_modules(VTERM QUIET IMPORTED_TARGET vterm>=0.2)
    if(VTERM_FOUND)
        add_library(linscp_vterm INTERFACE)
        target_link_libraries(linscp_vterm INTERFACE PkgConfig::VTERM)
        set(_LINSCP_VTERM_FOUND TRUE)
        message(STATUS "LinSCP: libvterm ${VTERM_VERSION} from pkg-config")
    endif()
endif()

if(NOT _LINSCP_VTERM_FOUND AND NOT LINSCP_FORCE_FETCH)
    find_path(VTERM_INCLUDE_DIR vterm.h)
    find_library(VTERM_LIBRARY NAMES vterm libvterm)
    if(VTERM_INCLUDE_DIR AND VTERM_LIBRARY)
        file(STRINGS "${VTERM_INCLUDE_DIR}/vterm.h" _vmin REGEX "#define VTERM_VERSION_MINOR")
        string(REGEX MATCH "[0-9]+" _vmin "${_vmin}")
        if(_vmin GREATER_EQUAL 2)
            add_library(linscp_vterm INTERFACE)
            target_include_directories(linscp_vterm INTERFACE "${VTERM_INCLUDE_DIR}")
            target_link_libraries(linscp_vterm INTERFACE "${VTERM_LIBRARY}")
            set(_LINSCP_VTERM_FOUND TRUE)
            message(STATUS "LinSCP: libvterm from ${VTERM_LIBRARY}")
        endif()
    endif()
endif()

if(NOT _LINSCP_VTERM_FOUND)
    if(NOT LINSCP_FETCH_DEPS)
        message(FATAL_ERROR "libvterm >= 0.2 not found. Install it (apt: libvterm-dev, brew: libvterm) "
                            "or configure with -DLINSCP_FETCH_DEPS=ON")
    endif()
    # libvterm has no CMake build; its sources are plain C99, so build them directly.
    FetchContent_Declare(libvterm
        URL      https://launchpad.net/libvterm/trunk/v0.3/+download/libvterm-0.3.3.tar.gz
        URL_HASH SHA256=09156f43dd2128bd347cbeebe50d9a571d32c64e0cf18d211197946aff7226e0
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_GetProperties(libvterm)
    if(NOT libvterm_POPULATED)
        FetchContent_Populate(libvterm)
    endif()
    file(GLOB _vterm_src "${libvterm_SOURCE_DIR}/src/*.c")
    add_library(linscp_vterm STATIC ${_vterm_src})
    target_include_directories(linscp_vterm
        PUBLIC  "${libvterm_SOURCE_DIR}/include"
        PRIVATE "${libvterm_SOURCE_DIR}/src")
    set_target_properties(linscp_vterm PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
    if(MSVC)
        target_compile_options(linscp_vterm PRIVATE /W0 /utf-8)
        target_compile_definitions(linscp_vterm PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(linscp_vterm PRIVATE -w)
    endif()
    message(STATUS "LinSCP: libvterm 0.3.3 built from source")
endif()
add_library(linscp::vterm ALIAS linscp_vterm)
