include(FetchContent)

FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/releases/download/v1.16.0/googletest-1.16.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP ON
    FIND_PACKAGE_ARGS NAMES GTest
)

set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

add_executable(
    hamarc_tests
    test_archiver.cpp
)

add_dependencies(hamarc_tests hamarc)

target_link_libraries(
    hamarc_tests
    PRIVATE
        GTest::gtest_main
)

target_compile_definitions(
    hamarc_tests
    PRIVATE
        RESOURCES_DIR=\"${CMAKE_SOURCE_DIR}/tests/resources\"
        HAMARC_EXE_PATH=\"$<TARGET_FILE:hamarc>\"
)

include(GoogleTest)
gtest_discover_tests(hamarc_tests)

add_executable(hamming_tests unit_tests.cpp)
target_link_libraries(hamming_tests PRIVATE hamarc_lib GTest::gtest_main)
gtest_discover_tests(hamming_tests)
add_test(NAME HamArcCLI.ArchiveOperations
  COMMAND ${CMAKE_COMMAND} -DHAMARC=$<TARGET_FILE:hamarc>
          -P ${CMAKE_CURRENT_SOURCE_DIR}/archive_operations.cmake)
