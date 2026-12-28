cmake_minimum_required(VERSION 3.21)
# Murmur's version: here only (CHANGELOG.md headings and the git tags vX.Y.Z follow it)
project(Murmur VERSION 0.25.1 LANGUAGES C CXX)

# LuaJIT's own makefile: macOS needs a deployment target, Linux position-independent code (the
# executable is PIE there)
if(APPLE)
    set(LUAJIT_MAKE_FLAGS MACOSX_DEPLOYMENT_TARGET=12.0)
else()
    set(LUAJIT_MAKE_FLAGS CFLAGS=-fPIC)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)   # src/murmur.qrc: files built into the program (the New plugin template)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Multimedia)
find_package(ZLIB REQUIRED)   # MCCP compression
find_package(SQLite3 REQUIRED) # the sqlite3 Lua library (macOS ships sqlite)
if(NOT TARGET SQLite3::SQLite3)   # CMake before 4.x names it SQLite::SQLite3 (Ubuntu 24.04)
    add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
endif()

# --- LuaJIT 2.1 (what the Aardwolf MUSHclient package runs: ffi, bit, jit) ---
# Built with its own makefile, in a copy inside the build folder.
include(ExternalProject)
set(LUAJIT_SRC ${CMAKE_SOURCE_DIR}/third_party/LuaJIT-2.1)
set(LUAJIT_BUILD ${CMAKE_BINARY_DIR}/luajit)
ExternalProject_Add(luajit_build
    SOURCE_DIR ${LUAJIT_SRC}
    CONFIGURE_COMMAND ${CMAKE_COMMAND} -E copy_directory ${LUAJIT_SRC} ${LUAJIT_BUILD}
    BUILD_COMMAND make -C ${LUAJIT_BUILD}/src libluajit.a ${LUAJIT_MAKE_FLAGS}
    BUILD_BYPRODUCTS ${LUAJIT_BUILD}/src/libluajit.a
    INSTALL_COMMAND "")
add_library(luajit INTERFACE)
target_include_directories(luajit INTERFACE ${LUAJIT_SRC}/src)
target_link_libraries(luajit INTERFACE ${LUAJIT_BUILD}/src/libluajit.a)
if(NOT APPLE)
    target_link_libraries(luajit INTERFACE m dl)   # macOS has these in libSystem
endif()
add_dependencies(luajit luajit_build)

# --- LPeg 1.0.2 (MUSHclient builds it in; the package's json.lua needs it) ---
set(LPEG_DIR ${CMAKE_SOURCE_DIR}/third_party/lpeg-1.0.2)
add_library(lpeg STATIC
    ${LPEG_DIR}/lpcap.c ${LPEG_DIR}/lpcode.c ${LPEG_DIR}/lpprint.c
    ${LPEG_DIR}/lptree.c ${LPEG_DIR}/lpvm.c)
target_link_libraries(lpeg PUBLIC luajit)
target_compile_options(lpeg PRIVATE -w)

# --- lsqlite3 (MUSHclient's copy; plugins use sqlite3.open) ---
add_library(lsqlite3 STATIC third_party/lsqlite3/lsqlite3.c)
target_link_libraries(lsqlite3 PUBLIC luajit SQLite3::SQLite3)
target_compile_options(lsqlite3 PRIVATE -w)

# --- LuaSocket 3.1.0 C cores (socket.core, mime.core); the Lua parts come from the package ---
set(LS_DIR ${CMAKE_SOURCE_DIR}/third_party/luasocket-3.1.0/src)
add_library(luasocket STATIC
    ${LS_DIR}/luasocket.c ${LS_DIR}/timeout.c ${LS_DIR}/buffer.c ${LS_DIR}/io.c ${LS_DIR}/auxiliar.c
    ${LS_DIR}/compat.c ${LS_DIR}/options.c ${LS_DIR}/inet.c ${LS_DIR}/except.c ${LS_DIR}/select.c
    ${LS_DIR}/tcp.c ${LS_DIR}/udp.c ${LS_DIR}/usocket.c ${LS_DIR}/mime.c)
target_link_libraries(luasocket PUBLIC luajit)
target_compile_options(luasocket PRIVATE -w)

# --- MUSHclient's own bit library (bit.test, bit.clear, ...), merged over LuaJIT's bit ---
add_library(mushbits STATIC third_party/mushclient/bits.c)
target_link_libraries(mushbits PUBLIC luajit)
target_compile_options(mushbits PRIVATE -w)

# --- the client ---
add_executable(Murmur MACOSX_BUNDLE
    src/main.cpp
    src/MainWindow.cpp src/MainWindow.h
    src/Notepad.cpp src/Notepad.h
    src/ConfigDialog.cpp src/ConfigDialog.h
    src/Updates.cpp src/Updates.h
    src/Telnet.cpp src/Telnet.h
    src/Ansi.cpp src/Ansi.h
    src/World.cpp src/World.h
    src/Plugin.cpp src/Plugin.h
    src/LuaApi.cpp src/LuaApi.h
    src/LuaUtil.cpp src/LuaUtil.h
    src/LuaWindows.cpp
    src/SoundService.cpp src/SoundService.h
    src/LuaRex.cpp
    src/LuaView.cpp
    src/LuaAsync.cpp
    src/LuaData.cpp
    src/WinCompat.cpp
    src/MiniWindow.cpp src/MiniWindow.h
    src/OutputArea.cpp src/OutputArea.h
    src/PluginsDialog.cpp src/PluginsDialog.h
    src/PluginCheck.cpp src/PluginCheck.h
    src/murmur.qrc)
# ffi.C finds WinCompat's functions by name in the running program: Linux only lists an
# executable's functions for that when they are exported (macOS always does)
set_target_properties(Murmur PROPERTIES ENABLE_EXPORTS ON)
# Check for Updates runs git in the clone Murmur was built from
target_compile_definitions(Murmur PRIVATE MURMUR_SOURCE_DIR="${CMAKE_SOURCE_DIR}" MURMUR_VERSION="${PROJECT_VERSION}")
# the version in Finder's Get Info; the bundle identifier: without one macOS never shows its file panel
# (Plugins > Add..., utils.filepicker: QFileDialog came back empty at once, 28 Dec)
set_target_properties(Murmur PROPERTIES MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
                                        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
                                        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.aard-aoric.murmur)
target_link_libraries(Murmur PRIVATE SQLite3::SQLite3 Qt6::Widgets Qt6::Network Qt6::Multimedia ZLIB::ZLIB lpeg lsqlite3 luasocket mushbits)
if(APPLE)
    target_link_libraries(Murmur PRIVATE "-framework CoreAudio")   # src/SoundService.cpp
endif()
