cmake_minimum_required(VERSION 3.22.1)
project(voxnexus_asr_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../../..")
set(VOXNEXUS_SDK_ABI_DIR "${REPO_ROOT}/third_party/VoxNexus-sherpa-mnn/${ANDROID_ABI}")

if(NOT EXISTS "${VOXNEXUS_SDK_ABI_DIR}/lib")
    message(FATAL_ERROR
        "VoxNexus-sherpa-mnn prebuilt SDK for ${ANDROID_ABI} not found at ${VOXNEXUS_SDK_ABI_DIR}/lib.\n"
        "Run ./scripts/fetch-prebuilt-sdk.sh from the repository root first.")
endif()

add_library(voxnexus_asr_jni SHARED
    voxnexus_asr_jni.cpp
)

target_include_directories(voxnexus_asr_jni PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${VOXNEXUS_SDK_ABI_DIR}/include"
)

find_library(ANDROID_LOG_LIB log REQUIRED)
find_library(ANDROID_LIB android REQUIRED)

if(EXISTS "${VOXNEXUS_SDK_ABI_DIR}/lib/libsherpa-mnn-c-api.so" AND EXISTS "${VOXNEXUS_SDK_ABI_DIR}/lib/libMNN.so")
    message(STATUS "Linking VoxNexus-sherpa-mnn shared libraries for ${ANDROID_ABI}")
    add_library(mnn_prebuilt SHARED IMPORTED)
    set_target_properties(mnn_prebuilt PROPERTIES
        IMPORTED_LOCATION "${VOXNEXUS_SDK_ABI_DIR}/lib/libMNN.so"
    )
    add_library(sherpa_mnn_c_api_prebuilt SHARED IMPORTED)
    set_target_properties(sherpa_mnn_c_api_prebuilt PROPERTIES
        IMPORTED_LOCATION "${VOXNEXUS_SDK_ABI_DIR}/lib/libsherpa-mnn-c-api.so"
    )
    target_link_libraries(voxnexus_asr_jni PRIVATE
        sherpa_mnn_c_api_prebuilt
        mnn_prebuilt
        ${ANDROID_LOG_LIB}
        ${ANDROID_LIB}
        m
        dl
    )
else()
    file(GLOB VOXNEXUS_STATIC_LIBS "${VOXNEXUS_SDK_ABI_DIR}/lib/*.a")
    if(NOT VOXNEXUS_STATIC_LIBS)
        message(FATAL_ERROR "No shared or static VoxNexus-sherpa-mnn libraries found in ${VOXNEXUS_SDK_ABI_DIR}/lib")
    endif()
    message(STATUS "Linking VoxNexus-sherpa-mnn static archives for ${ANDROID_ABI}")
    target_link_libraries(voxnexus_asr_jni PRIVATE
        -Wl,--start-group
        ${VOXNEXUS_STATIC_LIBS}
        -Wl,--end-group
        ${ANDROID_LOG_LIB}
        ${ANDROID_LIB}
        m
        dl
    )
endif()

target_link_options(voxnexus_asr_jni PRIVATE
    "-Wl,--gc-sections"
    "-Wl,-z,max-page-size=16384"
)
