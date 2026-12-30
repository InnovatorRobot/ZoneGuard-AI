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
    stay_filter_test.cpp
    notification_test.cpp
    tracker_test.cpp
    duplicates_test.cpp
    detector_test.cpp
    manifest_test.cpp
    box_motion_test.cpp
    pairing_test.cpp
    pose_estimator_test.cpp
    action_recognizer_test.cpp
    pipeline_test.cpp
)
target_compile_definitions(core_tests PRIVATE
    ZONEGUARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
    ZONEGUARD_MANIFESTS="${CMAKE_SOURCE_DIR}/models/onnx"
)
target_link_libraries(core_tests PRIVATE zoneguard_core GTest::gtest_main)

find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Test)
add_executable(ui_tests
    main_window_test.cpp
    frame_source_test.cpp
    settings_store_test.cpp
    source_address_test.cpp
    theme_test.cpp
    video_widget_test.cpp
)
target_compile_definitions(ui_tests PRIVATE
    ZONEGUARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
target_link_libraries(ui_tests PRIVATE zoneguard_ui Qt${QT_VERSION_MAJOR}::Test GTest::gtest)

add_executable(engine_tests engine_test.cpp)
target_compile_definitions(engine_tests PRIVATE
    ZONEGUARD_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data"
)
target_link_libraries(engine_tests PRIVATE
    zoneguard_engine_lib Qt${QT_VERSION_MAJOR}::Test GTest::gtest)

set_target_properties(core_tests ui_tests engine_tests PROPERTIES BUILD_RPATH "${ORT_ROOT}/lib")

gtest_discover_tests(core_tests)
# Registered as one test: discovery would start Qt without a display.
add_test(NAME ui_tests COMMAND ui_tests)
add_test(NAME engine_tests COMMAND engine_tests)
set_tests_properties(ui_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
