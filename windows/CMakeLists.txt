# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0

cmake_minimum_required(VERSION 3.16)
project(VoxNexusOpenASRWindows VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SHERPA_MNN_SDK_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/windows-x64"
    CACHE PATH "Path to staged VoxNexus-sherpa-mnn Windows x64 SDK")

if(NOT EXISTS "${SHERPA_MNN_SDK_DIR}/include/sherpa-mnn/c-api/c-api.h")
  message(FATAL_ERROR
    "VoxNexus-sherpa-mnn Windows SDK not found at ${SHERPA_MNN_SDK_DIR}.\n"
    "Run ./scripts/fetch-prebuilt-sdk.sh first.")
endif()

add_executable(VoxNexusOpenASR WIN32
  src/main_win32.cc
  src/miniz_tinf.c
)

target_include_directories(VoxNexusOpenASR PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${SHERPA_MNN_SDK_DIR}/include"
)

target_compile_definitions(VoxNexusOpenASR PRIVATE
  UNICODE
  _UNICODE
  NOMINMAX
  PSAPI_VERSION=2
)

if(MINGW OR CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
  target_compile_options(VoxNexusOpenASR PRIVATE
    -O3
    -municode
    -Wall
    -Wextra
    "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=."
    "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=."
  )
  target_link_options(VoxNexusOpenASR PRIVATE
    -municode
    -mwindows
    -static
    -static-libgcc
    -static-libstdc++
    "-Wl,--exclude-libs=libgcc.a:libgcc_eh.a:libstdc++.a:libpthread.a:libwinpthread.a"
  )
  target_link_libraries(VoxNexusOpenASR PRIVATE
    "${SHERPA_MNN_SDK_DIR}/lib/libsherpa-mnn-c-api.dll.a"
    -Wl,-Bdynamic
    gdiplus
    winmm
    winhttp
    comdlg32
    ole32
    shell32
    psapi
    gdi32
    user32
    -Wl,-Bstatic
    stdc++
    winpthread
    gcc
    gcc_eh
  )
else()
  # Native MSVC build support on Windows 10/11
  target_compile_options(VoxNexusOpenASR PRIVATE /O2 /W3 /utf-8)
  target_link_libraries(VoxNexusOpenASR PRIVATE
    "${SHERPA_MNN_SDK_DIR}/lib/libsherpa-mnn-c-api.dll.a"
    gdiplus
    winmm
    winhttp
    comdlg32
    ole32
    shell32
    psapi
    gdi32
    user32
  )
endif()

install(TARGETS VoxNexusOpenASR RUNTIME DESTINATION .)
