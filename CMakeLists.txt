# /****************************************************************************
# Copyright (c) 2013-2014 cocos2d-x.org
# Copyright (c) 2019-present Axmol Engine contributors (see AUTHORS.md).
#
# https://axmol.dev/
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:

# The above copyright notice and this permission notice shall be included in
# all copies or substantial portions of the Software.

# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
# THE SOFTWARE.
# ****************************************************************************/

cmake_minimum_required(VERSION 3.22...4.1)

# The engine's own axmol/network/Downloader.h uses uint32_t without including <cstdint>, which GCC 16
# rejects. Those 2 errors were the ONLY errors of the first build (2026-09-30) and our retired
# build_probe.sh carried the same workaround. It was being passed per-invocation as
# `axmol build -xc -DAX_ENABLE_EXT_ASSETMANAGER=OFF`, which is fragile in a way that already bit us:
# health.py's --build called plain `axmol build` and would have failed on a COLD tree while a WARM one
# silently passed on the cached value. FORCE at every configure makes it a property of the project
# rather than of how someone remembered to invoke it. We do not use the AssetManager.
set(AX_ENABLE_EXT_ASSETMANAGER OFF CACHE BOOL "" FORCE)

# A compile_commands.json for the STANDING CHECKS. It used to come from `ninja -t commands`, which
# assumed a Ninja build tree; `axmol build` picks Make here, so the check read an empty command table
# and reported every host source file as uncompiled (verified 2026-09-30). This option is honoured by
# CMake for ANY generator, so the checks stop depending on which one the CLI chose.
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(APP_NAME BraveReverie)

project(${APP_NAME})

# One window on a double-click. The Win32 template's main.cpp used to allocate a second, console window in every
# build; `opt_CONSOLE` is the engine's own switch (AXBuildHelpers.cmake: subsystem + `_CONSOLE`), so a diagnostic
# run is a build flag rather than the shipped shape. The transcript still goes to `PROBE_LOG=<file>` either way.
option(BR_WIN32_CONSOLE "Win32: console subsystem and a log window (diagnostics)" OFF)
set(opt_CONSOLE ${BR_WIN32_CONSOLE} CACHE BOOL "" FORCE)

if(XCODE)
  set(CMAKE_XCODE_GENERATE_TOP_LEVEL_PROJECT_ONLY TRUE)
endif()

set(_is_axmol_embed FALSE)
set(_AX_USE_PREBUILT FALSE)

set(CMAKE_MODULE_PATH
  ${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules
)

# NOTE: The order of the cmake module "include(AXGame...)" statements matters
include(AXGameEngineOptions)
include(AXGameEngineSetup)

# The common cross-platforms source files and header files
file(GLOB_RECURSE GAME_HEADER CONFIGURE_DEPENDS
  Source/*.h Source/*.hpp
)

file(GLOB_RECURSE GAME_SOURCE CONFIGURE_DEPENDS
  Source/*.cpp Source/*.c
)

# The Bishamon adapter and its stub are two bodies for ONE class -- CMake picks exactly one (AX_ENABLE_BMB).
# The glob would otherwise compile both and the duplicate symbols would fail the link.
option(AX_ENABLE_BMB "Build the Bishamon (.bmb) oracle runtime -- dev-only, needs libgame.so + unicorn" OFF)
if(NOT AX_ENABLE_BMB)
  list(REMOVE_ITEM GAME_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/Source/fx/BmbEffect.cpp)
else()
  list(REMOVE_ITEM GAME_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/Source/fx/BmbEffectStub.cpp)
endif()

# ---- BOBS: the engine target (the boundary, made buildable) -----------------------------------
# The engine has no API yet, so the honest first artifact is not a directory move but a TARGET: the
# files that are already mechanism compile into `bobs`, and the app links it. Membership lives in
# cmake/bobs_sources.txt, which tools/bobs_boundary.py reads too -- one home for "this file is engine".
# A file leaves GAME_SOURCE so nothing is compiled twice; moving files into a bobs/ folder can wait.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/cmake/bobs_sources.txt" BOBS_SOURCES)
list(FILTER BOBS_SOURCES EXCLUDE REGEX "^#")
list(TRANSFORM BOBS_SOURCES STRIP)
list(FILTER BOBS_SOURCES EXCLUDE REGEX "^$")
list(TRANSFORM BOBS_SOURCES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")

add_library(bobs STATIC ${BOBS_SOURCES})
# The two roots the engine's own headers live under: `res/...` resolves from Source, `AppPaths.h` from
# Source/app (the app target gets the same two through GAME_INC_DIRS).
target_include_directories(bobs PUBLIC
  "${CMAKE_CURRENT_SOURCE_DIR}/Source"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/app"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/core")

# The glob above is the game; an engine source compiled into both targets would be a duplicate definition
# waiting for the linker to prefer one.
list(REMOVE_ITEM GAME_SOURCE ${BOBS_SOURCES})

# The video probe (VideoNode) is an MVP feature with no hotpath use yet, and it needs FFmpeg. It defaults OFF on
# every platform so a build does not depend on a specific FFmpeg ABI; an opt-in build passes
# -DAX_ENABLE_VIDEO_PROBE=ON and supplies the five libav modules.
option(AX_ENABLE_VIDEO_PROBE "Build the FFmpeg video probe (VideoNode) -- OFF gives a stub that reports the gap" ${_AX_VIDEO_DEFAULT})
if(AX_ENABLE_VIDEO_PROBE)
  list(REMOVE_ITEM GAME_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/Source/core/VideoNodeStub.cpp)
else()
  list(REMOVE_ITEM GAME_SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/Source/core/VideoNode.cpp)
endif()

set(GAME_INC_DIRS
  "${CMAKE_CURRENT_SOURCE_DIR}/Source"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/app"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/core"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/battle"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/party"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/results"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/unit"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/equip"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/home"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/visioncard"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/modes"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/fx"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/dev"
  "${CMAKE_CURRENT_SOURCE_DIR}/Source/state"
)

set(content_folder
  "${CMAKE_CURRENT_SOURCE_DIR}/Content"
)

if(APPLE)
  ax_mark_multi_resources(common_content_files RES_TO "Resources" FOLDERS ${content_folder})
elseif(WINDOWS)
  ax_mark_multi_resources(common_content_files RES_TO "Content" FOLDERS ${content_folder})
endif()

include(AXGameSourceSetup)

# mark app complie info and libs info
set(APP_SOURCES
  ${GAME_HEADER}
  ${GAME_SOURCE}
)

include(AXGameTargetSetup)

# mark app resources, resource will be copy auto after mark
ax_setup_app_config(${APP_NAME})

# Add any libraries you need to link to the project after this point

# ---- the extracted Bishamon runtime ------------------------------------
# The client's own ml::bm / ml::bmfw middleware (tools/bmbhost), mapped from libgame.so under
# Unicorn and driven from this app's GL context. BMB_NO_MAIN: no CLI half; BMB_USE_AXMOL_GL:
# Axmol's glad GL headers and no EGL of its own. Design: ../../docs/bmb_axmol_adapter.md
#
# OPT-IN, DEFAULT OFF (user ruling 2026-11-15, DECISION_LOG.md): Effekseer is the production path on every
# platform, and BMB is a dev-only A/B oracle. Off means bmbhost, libgame.so and unicorn are not compiled or
# linked -- which is what lets a win32 build exist at all. ON for a session that needs the oracle:
#   cmake -DAX_ENABLE_BMB=ON ...   (or -DAX_ENABLE_BMB=ON on the axmol CLI's -x)
# The BmbEffect.h interface is guarded by AX_ENABLE_BMB, so a reader sees one stub rather than a link error.
if(AX_ENABLE_BMB)
  target_sources(${APP_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/bmbhost/bmbhost.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/fx/BmbEffect.cpp)
  target_compile_definitions(${APP_NAME} PRIVATE BMB_NO_MAIN BMB_USE_AXMOL_GL AX_ENABLE_BMB)
  target_include_directories(${APP_NAME} PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../../tools/bmbhost)
  target_link_libraries(${APP_NAME} unicorn)
else()
  # The stub replaces the adapter: same class, no runtime. Keeps the A/B call sites compiling unchanged.
  target_sources(${APP_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source/fx/BmbEffectStub.cpp)
endif()
# png is the engine's own dependency (not the oracle's), so it stays outside the guard.
target_link_libraries(${APP_NAME} png)
# The engine target. One-way: bobs knows nothing about the game, and the app knows bobs.
target_link_libraries(${APP_NAME} bobs)
# FP-CONTRACTION PARITY (read 2026-10-16): the CLIENT's ARM64 formula chain is UN-contracted -- no
# `fmadd`/`fmsub` anywhere in `calcAttack` 0x1b26b44 or `calcMagicRecover` 0x1b2847c, only separate
# `fmul`/`fadd`/`fdiv`. This target compiles with -O2 plus the toolchain's `-mfma`, where GCC's default
# `-ffp-contract=fast` contracts mul+add into FMA (ONE rounding instead of two): the app object had 2 such
# sites in DamageCalc.cpp (`damageCalcRecover`) and 13 in MainScene.cpp, while the oracle/diff build
# (`g++ -std=c++23 -O1`, no -mfma) is un-contracted -- and it is the diff build the vectors verified. Our
# arithmetic must evaluate the way the client's does.
if(MSVC)
  # MSVC has no -ffp-contract; /fp:precise is its documented counterpart. NOT yet verified against the damage
  # oracle on Windows -- the guarantee needs a Windows vector run before it can be claimed there.
  target_compile_options(${APP_NAME} PRIVATE /fp:precise)
else()
  target_compile_options(${APP_NAME} PRIVATE -ffp-contract=off)
endif()

if(AX_ENABLE_VIDEO_PROBE)
  # The video probe's decoder (VideoNode): FFmpeg demuxes the two-stream Matroska and decodes VP9/Opus.
  # Linux uses the system pkg-config modules; a Windows/macOS build supplies the same four libraries.
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavformat libavcodec libavutil libswscale libswresample)
  target_link_libraries(${APP_NAME} PkgConfig::FFMPEG)
  # The video audio path talks to the same OpenAL context the engine's AudioEngine owns.
  target_link_libraries(${APP_NAME} OpenAL)
endif()

# Default Platform-specific setup
include(AXGamePlatformSetup)

# Make sure the AXGameFinalSetup is included at the end of this file
include(AXGameFinalSetup)
