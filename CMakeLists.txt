cmake_minimum_required(VERSION 3.16)

project(ZoneGuardAI
    VERSION 0.1.0
    DESCRIPTION "Human fall detection with monitoring zones"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- OpenCV -------------------------------------------------------------------
find_package(OpenCV REQUIRED COMPONENTS core imgproc imgcodecs videoio)
message(STATUS "Using OpenCV ${OpenCV_VERSION}")

# --- Threads ------------------------------------------------------------------
find_package(Threads REQUIRED)

# --- JSON -----------------------------------------------------------------------
# Only headers, so the finished program does not depend on it.
include(FetchContent)
FetchContent_Declare(json
    URL "https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz"
    URL_HASH "SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d"
)
FetchContent_MakeAvailable(json)

# --- ONNX Runtime -------------------------------------------------------------
# Use a system/SDK install if ONNXRUNTIME_ROOT is provided, otherwise download
# the official prebuilt release. Override the version with -DORT_VERSION=...
set(ORT_VERSION "1.17.1" CACHE STRING "ONNX Runtime version to download")

if(DEFINED ONNXRUNTIME_ROOT)
    set(ORT_ROOT "${ONNXRUNTIME_ROOT}")
    message(STATUS "Using ONNX Runtime from ONNXRUNTIME_ROOT=${ORT_ROOT}")
else()
    if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux" OR NOT CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$")
        message(FATAL_ERROR
            "ONNX Runtime is only downloaded for Linux on x86-64, not for "
            "${CMAKE_SYSTEM_NAME} on ${CMAKE_SYSTEM_PROCESSOR}. Install it yourself and set "
            "-DONNXRUNTIME_ROOT=/path/to/onnxruntime. Other systems are not tested.")
    endif()
    # For another ORT_VERSION, also pass its checksum.
    set(ORT_SHA256 "89b153af88746665909c758a06797175ae366280cbf25502c41eb5955f9a555e"
        CACHE STRING "SHA-256 of the ONNX Runtime download")
    FetchContent_Declare(onnxruntime
        URL "https://github.com/microsoft/onnxruntime/releases/download/v${ORT_VERSION}/onnxruntime-linux-x64-${ORT_VERSION}.tgz"
        URL_HASH "SHA256=${ORT_SHA256}"
    )
    FetchContent_MakeAvailable(onnxruntime)
    set(ORT_ROOT "${onnxruntime_SOURCE_DIR}")
    message(STATUS "Using downloaded ONNX Runtime ${ORT_VERSION} at ${ORT_ROOT}")
endif()

add_library(onnxruntime SHARED IMPORTED)
set_target_properties(onnxruntime PROPERTIES
    IMPORTED_LOCATION "${ORT_ROOT}/lib/libonnxruntime.so"
    INTERFACE_INCLUDE_DIRECTORIES "${ORT_ROOT}/include"
)

# --- Model descriptions -------------------------------------------------------
# Built in for models that come without one, see src/core/manifest.h.
foreach(model detector pose)
    set(manifest "${CMAKE_CURRENT_SOURCE_DIR}/models/onnx/${model}.manifest.json")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${manifest}")
    string(TOUPPER "${model}_MANIFEST" variable)
    file(READ "${manifest}" ${variable})
endforeach()
configure_file(src/core/src/builtin_manifests.h.in generated/builtin_manifests.h @ONLY)

# --- Sources ------------------------------------------------------------------
# Finds people and decides what is an alert.
add_library(zoneguard_core STATIC
    src/core/types.h
    src/core/turned.h
    src/core/detector.h
    src/core/pose_estimator.h
    src/core/box_motion.h
    src/core/pairing.h
    src/core/tracker.h
    src/core/duplicates.h
    src/core/fall_filter.h
    src/core/zone.h
    src/core/notification.h
    src/core/pipeline.h
    src/core/session.h
    src/core/absence_filter.h
    src/core/src/absence_filter.cpp
    src/core/fall_rules.h
    src/core/src/fall_rules.cpp
    src/core/entry_filter.h
    src/core/quiet_scene.h
    src/core/stay_filter.h
    src/core/src/quiet_scene.cpp
    src/core/src/stay_filter.cpp
    src/core/src/entry_filter.cpp
    src/core/manifest.h
    src/core/boxes.h
    src/core/planes.h
    src/core/src/manifest.cpp
    src/core/src/session.cpp
    src/core/src/detector.cpp
    src/core/src/pose_estimator.cpp
    src/core/src/box_motion.cpp
    src/core/src/pairing.cpp
    src/core/src/tracker.cpp
    src/core/src/duplicates.cpp
    src/core/src/fall_filter.cpp
    src/core/src/zone.cpp
    src/core/src/notification.cpp
    src/core/src/pipeline.cpp
)
target_include_directories(zoneguard_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${OpenCV_INCLUDE_DIRS}
)
target_include_directories(zoneguard_core PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated)
target_link_libraries(zoneguard_core PUBLIC
    ${OpenCV_LIBS}
    onnxruntime
    Threads::Threads
)

# Cameras, videos and their addresses.
add_library(zoneguard_vision STATIC
    src/vision/frame_source.h
    src/vision/sha256.h
    src/vision/source_address.h
    src/vision/src/frame_source.cpp
    src/vision/src/sha256.cpp
    src/vision/src/source_address.cpp
)
target_link_libraries(zoneguard_vision PUBLIC zoneguard_core)

# The background program of the Electron app.
add_library(zoneguard_engine_lib STATIC
    src/engine/engine.h
    src/engine/event_loop.h
    src/engine/json.h
    src/engine/message_writer.h
    src/engine/settings_store.h
    src/engine/src/engine.cpp
    src/engine/src/event_loop.cpp
    src/engine/src/message_writer.cpp
    src/engine/src/settings_store.cpp
)
target_link_libraries(zoneguard_engine_lib PUBLIC
    zoneguard_vision
    nlohmann_json::nlohmann_json
)

add_executable(zoneguard-engine src/engine/src/main.cpp)
target_link_libraries(zoneguard-engine PRIVATE zoneguard_engine_lib)

# Default location of the exported ONNX models (overridable at runtime via the
# ZONEGUARD_MODELS_DIR environment variable).
target_compile_definitions(zoneguard-engine PRIVATE
    ZONEGUARD_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models/onnx"
)

# The engine with ONNX Runtime beside it, for the installer of desktop/:
#   cmake --install build --component engine --prefix <folder>
set_target_properties(zoneguard-engine PROPERTIES
    BUILD_RPATH "${ORT_ROOT}/lib"
    INSTALL_RPATH "$ORIGIN"
)
install(TARGETS zoneguard-engine RUNTIME DESTINATION . COMPONENT engine)
file(GLOB ORT_LIBRARIES "${ORT_ROOT}/lib/libonnxruntime.so.*")
install(FILES ${ORT_LIBRARIES} DESTINATION . COMPONENT engine)
foreach(file LICENSE ThirdPartyNotices.txt)
    install(FILES "${ORT_ROOT}/${file}" DESTINATION .
        RENAME "onnxruntime-${file}" COMPONENT engine OPTIONAL)
endforeach()

install(FILES "${json_SOURCE_DIR}/LICENSE.MIT" DESTINATION .
    RENAME "nlohmann-json-LICENSE" COMPONENT engine)

# --- Tests --------------------------------------------------------------------
option(ZONEGUARD_BUILD_TESTS "Build the unit tests" OFF)
if(ZONEGUARD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
