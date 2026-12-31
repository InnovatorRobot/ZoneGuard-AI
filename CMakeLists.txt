cmake_minimum_required(VERSION 3.16)

project(ZoneGuardAI
    VERSION 0.1.0
    DESCRIPTION "Human fall detection with monitoring zones"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt code generators (moc/uic/rcc).
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# --- Qt: prefer Qt6, fall back to Qt5 -----------------------------------------
# The codebase is written to compile against either major version.
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets)
message(STATUS "Using Qt ${QT_VERSION_MAJOR} (${Qt${QT_VERSION_MAJOR}_VERSION})")

# Plays the alarm sound. Without it the app falls back to the system beep.
find_package(Qt${QT_VERSION_MAJOR} QUIET OPTIONAL_COMPONENTS Multimedia)

# --- OpenCV -------------------------------------------------------------------
find_package(OpenCV REQUIRED)
message(STATUS "Using OpenCV ${OpenCV_VERSION}")

# --- Threads ------------------------------------------------------------------
find_package(Threads REQUIRED)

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
    include(FetchContent)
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
# Qt-free vision core, shared by the app and the tests.
add_library(zoneguard_core STATIC
    src/core/types.h
    src/core/detector.h
    src/core/pose_estimator.h
    src/core/box_motion.h
    src/core/pairing.h
    src/core/tracker.h
    src/core/duplicates.h
    src/core/drawing.h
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
    src/core/src/drawing.cpp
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

# Capture source and saved settings, shared by both apps. Needs only Qt Core.
add_library(zoneguard_vision STATIC
    src/vision/frame_source.h
    src/vision/source_address.h
    src/ui/settings_store.h
    src/vision/src/frame_source.cpp
    src/vision/src/source_address.cpp
    src/ui/src/settings_store.cpp
)
target_link_libraries(zoneguard_vision PUBLIC
    zoneguard_core
    Qt${QT_VERSION_MAJOR}::Core
)

# Detection without a window: the background program of the Electron app.
add_library(zoneguard_engine_lib STATIC
    src/engine/engine.h
    src/engine/message_writer.h
    src/engine/src/engine.cpp
    src/engine/src/message_writer.cpp
)
target_link_libraries(zoneguard_engine_lib PUBLIC zoneguard_vision)

add_executable(zoneguard-engine src/engine/src/main.cpp)
target_link_libraries(zoneguard-engine PRIVATE zoneguard_engine_lib)

# Qt window.
add_library(zoneguard_ui STATIC
    src/ui/alert_notifier.h
    src/ui/video_widget.h
    src/ui/main_window.h
    src/ui/control_style.h
    src/ui/src/control_style.cpp
    src/ui/theme.h
    src/ui/src/theme.cpp
    src/ui/alert_item_delegate.h
    src/ui/src/alert_item_delegate.cpp
    src/ui/src/alert_notifier.cpp
    src/ui/src/video_widget.cpp
    src/ui/src/main_window.cpp
    assets/alarm.qrc
)
target_link_libraries(zoneguard_ui PUBLIC
    zoneguard_vision
    Qt${QT_VERSION_MAJOR}::Widgets
)

if(TARGET Qt${QT_VERSION_MAJOR}::Multimedia)
    target_link_libraries(zoneguard_ui PUBLIC Qt${QT_VERSION_MAJOR}::Multimedia)
    target_compile_definitions(zoneguard_ui PRIVATE ZONEGUARD_HAS_MULTIMEDIA)
else()
    message(WARNING "Qt Multimedia not found: alerts will only use the system beep")
endif()

add_executable(zoneguard src/main.cpp)
target_link_libraries(zoneguard PRIVATE zoneguard_ui)

# Default location of the exported ONNX models (overridable at runtime via the
# ZONEGUARD_MODELS_DIR environment variable).
foreach(target zoneguard_ui zoneguard-engine)
    target_compile_definitions(${target} PRIVATE
        ZONEGUARD_MODELS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/models/onnx"
    )
endforeach()

# Let the executables find libonnxruntime.so at runtime.
set_target_properties(zoneguard zoneguard-engine PROPERTIES
    BUILD_RPATH "${ORT_ROOT}/lib"
    INSTALL_RPATH "${ORT_ROOT}/lib"
)

# The engine with ONNX Runtime beside it, for the installer of desktop/:
#   cmake --install build --component engine --prefix <folder>
set_target_properties(zoneguard-engine PROPERTIES INSTALL_RPATH "$ORIGIN")
install(TARGETS zoneguard-engine RUNTIME DESTINATION . COMPONENT engine)
file(GLOB ORT_LIBRARIES "${ORT_ROOT}/lib/libonnxruntime.so.*")
install(FILES ${ORT_LIBRARIES} DESTINATION . COMPONENT engine)
foreach(file LICENSE ThirdPartyNotices.txt)
    install(FILES "${ORT_ROOT}/${file}" DESTINATION .
        RENAME "onnxruntime-${file}" COMPONENT engine OPTIONAL)
endforeach()

# --- Tests --------------------------------------------------------------------
option(ZONEGUARD_BUILD_TESTS "Build the unit tests" OFF)
if(ZONEGUARD_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
