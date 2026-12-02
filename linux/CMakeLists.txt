# Copyright (c) 2026 VoxNexus
# Licensed under the Apache License, Version 2.0

cmake_minimum_required(VERSION 3.16)
project(VoxNexusOpenASRLinux VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT DEFINED TARGET_ARCH)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(TARGET_ARCH "arm64")
  else()
    set(TARGET_ARCH "x64")
  endif()
endif()

set(SHERPA_MNN_SDK_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/linux-${TARGET_ARCH}"
    CACHE PATH "Path to staged VoxNexus-sherpa-mnn Linux SDK")

if(NOT EXISTS "${SHERPA_MNN_SDK_DIR}/include/sherpa-mnn/c-api/c-api.h")
  message(FATAL_ERROR
    "VoxNexus-sherpa-mnn SDK not found at ${SHERPA_MNN_SDK_DIR}.\n"
    "Run ./scripts/fetch-prebuilt-sdk.sh first.")
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)
find_package(ZLIB REQUIRED)
find_package(Threads REQUIRED)

add_executable(voxnexus-openasr
  src/main_gtk.cc
  src/zip_extract.c
)

target_include_directories(voxnexus-openasr PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src"
  "${SHERPA_MNN_SDK_DIR}/include"
)

target_compile_options(voxnexus-openasr PRIVATE
  -O3
  -Wall
  -Wextra
  "-ffile-prefix-map=${CMAKE_CURRENT_SOURCE_DIR}=."
  "-ffile-prefix-map=${CMAKE_CURRENT_BINARY_DIR}=."
)

target_link_directories(voxnexus-openasr PRIVATE
  "${SHERPA_MNN_SDK_DIR}/lib"
)

target_link_libraries(voxnexus-openasr PRIVATE
  PkgConfig::GTK3
  ZLIB::ZLIB
  Threads::Threads
  sherpa-mnn-c-api
  MNN
  dl
  m
)

set_target_properties(voxnexus-openasr PROPERTIES
  BUILD_WITH_INSTALL_RPATH TRUE
  INSTALL_RPATH "\$ORIGIN/../lib"
)

target_link_options(voxnexus-openasr PRIVATE
  "-Wl,--disable-new-dtags"
  "-Wl,-z,noexecstack"
)

install(TARGETS voxnexus-openasr RUNTIME DESTINATION bin)
