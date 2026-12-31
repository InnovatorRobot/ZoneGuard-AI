find_package(GTest QUIET)
if(NOT GTest_FOUND)
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
        URL "https://github.com/google/googletest/archive/refs/tags/v1.14.0.tar.gz"
    )
    FetchContent_MakeAvailable(googletest)
endif()
include(GoogleTest)

add_executable(core_tests
    zone_test.cpp
    fall_filter_test.cpp
    fall_rules_test.cpp
    absence_filter_test.cpp
    entry_filter_test.cpp
    quiet_scene_test.cpp
    stay_filter_test.cpp
    notification_test.cpp
    tracker_test.cpp
    duplicates_test.cpp
    detector_test.cpp
    manifest_test.cpp
    box_motion_test.cpp
    pairing_test.cpp
    pose_estimator_test.cpp
    pipeline_test.cpp
)
target_compile_definitions(core_tests PRIVATE
    ZONEGUARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
    ZONEGUARD_MANIFESTS="${CMAKE_SOURCE_DIR}/models/onnx"
)
target_link_libraries(core_tests PRIVATE zoneguard_core GTest::gtest_main)

add_executable(engine_tests
    engine_test.cpp
    event_loop_test.cpp
    frame_source_test.cpp
    settings_store_test.cpp
    source_address_test.cpp
)
target_compile_definitions(engine_tests PRIVATE
    ZONEGUARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
target_link_libraries(engine_tests PRIVATE zoneguard_engine_lib GTest::gtest_main)

set_target_properties(core_tests engine_tests PROPERTIES BUILD_RPATH "${ORT_ROOT}/lib")

gtest_discover_tests(core_tests)
gtest_discover_tests(engine_tests)
