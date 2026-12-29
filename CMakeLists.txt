cmake_minimum_required(VERSION 3.20)
# Keep the full Python version for consumers. CMake project versions are numeric.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/pyproject.toml")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/pyproject.toml" shuttle_version_line REGEX "^version = ")
if(NOT shuttle_version_line MATCHES [[^version = "(([0-9]+[.][0-9]+[.][0-9]+)((a|b|rc)[0-9]+)?)"$]])
    message(FATAL_ERROR "Expected a canonical Shuttle release version in pyproject.toml")
endif()
set(SHUTTLE_FULL_VERSION "${CMAKE_MATCH_1}")
project(shm_ring_lab VERSION "${CMAKE_MATCH_2}" LANGUAGES CXX)

include(GNUInstallDirs)

if(WIN32)
    set(SHM_RING_PLATFORM_SOURCE src/platform/backend_windows.cpp src/platform/pipe_windows.cpp)
elseif(UNIX)
    set(SHM_RING_PLATFORM_SOURCE src/platform/backend_posix.cpp src/platform/pipe_posix.cpp)
else()
    message(FATAL_ERROR "shm-ring-lab supports Windows and POSIX platforms only")
endif()

find_package(Threads REQUIRED)

add_library(shm_ring_lab
    src/session.cpp
    ${SHM_RING_PLATFORM_SOURCE})
add_library(Shuttle::shuttle ALIAS shm_ring_lab)
set_target_properties(shm_ring_lab PROPERTIES EXPORT_NAME shuttle)
target_compile_features(shm_ring_lab PUBLIC cxx_std_20)
target_include_directories(shm_ring_lab
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(shm_ring_lab PUBLIC Threads::Threads)
if(UNIX AND NOT APPLE)
    target_link_libraries(shm_ring_lab PUBLIC rt)
endif()
if(MSVC)
    target_compile_options(shm_ring_lab PRIVATE /W4 /permissive-)
else()
    target_compile_options(shm_ring_lab PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Embedded builds contribute only the library, even when the parent enables tests.
if(NOT CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    return()
endif()

include(CMakePackageConfigHelpers)
set(shuttle_cmake_dir "${CMAKE_INSTALL_LIBDIR}/cmake/Shuttle")
configure_package_config_file(cmake/ShuttleConfig.cmake.in
    "${CMAKE_CURRENT_BINARY_DIR}/ShuttleConfig.cmake"
    INSTALL_DESTINATION "${shuttle_cmake_dir}")
write_basic_package_version_file("${CMAKE_CURRENT_BINARY_DIR}/ShuttleConfigVersion.cmake"
    COMPATIBILITY SameMinorVersion)

install(TARGETS shm_ring_lab EXPORT ShuttleTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(FILES include/shm_ring_lab/session.hpp DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/shm_ring_lab")
install(FILES LICENSE DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/Shuttle")
install(EXPORT ShuttleTargets NAMESPACE Shuttle:: DESTINATION "${shuttle_cmake_dir}")
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/ShuttleConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/ShuttleConfigVersion.cmake"
    DESTINATION "${shuttle_cmake_dir}")

option(BUILD_TESTING "Build process tests and their demo peers" ON)
option(SHUTTLE_BUILD_EXAMPLES "Build the standalone demo and RPC example" ON)
option(BUILD_TYPED_EXAMPLES "Build the optional typed message example and codec tests" OFF)
option(BUILD_FRAGMENT_EXAMPLES "Build the optional fragment and reassembly tests" OFF)
option(BUILD_BENCHMARKS "Build non-gating benchmark helpers" OFF)

if(SHUTTLE_BUILD_EXAMPLES OR BUILD_TESTING)
    add_executable(shm_ring_demo examples/shm_ring_demo.cpp)
    target_link_libraries(shm_ring_demo PRIVATE shm_ring_lab)
    add_executable(shm_ring_rpc examples/shm_ring_rpc.cpp)
    target_link_libraries(shm_ring_rpc PRIVATE shm_ring_lab)
endif()

if(BUILD_TYPED_EXAMPLES)
    add_executable(shm_ring_typed examples/shm_ring_typed.cpp)
    target_link_libraries(shm_ring_typed PRIVATE shm_ring_lab)
endif()

if(BUILD_TESTING)
    enable_testing()
    add_executable(shm_ring_test_peer tests/test_peer.cpp)
    target_include_directories(shm_ring_test_peer PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(shm_ring_test_peer PRIVATE shm_ring_lab)
    add_executable(shm_ring_tests tests/integration.cpp)
    target_link_libraries(shm_ring_tests PRIVATE shm_ring_lab Threads::Threads)
    add_test(NAME shm_ring_correctness
        COMMAND shm_ring_tests $<TARGET_FILE:shm_ring_test_peer> $<TARGET_FILE:shm_ring_demo>)
    set_tests_properties(shm_ring_correctness PROPERTIES TIMEOUT 90)
    add_test(NAME shm_ring_rpc_example COMMAND shm_ring_tests --rpc-demo $<TARGET_FILE:shm_ring_rpc>)
    set_tests_properties(shm_ring_rpc_example PROPERTIES TIMEOUT 20)

    if(BUILD_TYPED_EXAMPLES)
        target_compile_definitions(shm_ring_tests PRIVATE SHM_RING_TEST_TYPED)
        add_executable(shm_ring_typed_protocol_tests tests/typed_protocol.cpp)
        target_compile_features(shm_ring_typed_protocol_tests PRIVATE cxx_std_20)
        add_test(NAME shm_ring_typed_protocol COMMAND shm_ring_typed_protocol_tests)
        add_test(NAME shm_ring_typed_example COMMAND shm_ring_tests --typed-demo $<TARGET_FILE:shm_ring_typed>)
        set_tests_properties(shm_ring_typed_example PROPERTIES TIMEOUT 20)
    endif()

    if(BUILD_FRAGMENT_EXAMPLES)
        target_compile_definitions(shm_ring_tests PRIVATE SHM_RING_TEST_FRAGMENTS)
        add_test(NAME shm_ring_ordered_channel COMMAND shm_ring_tests --ordered-channel)
        add_test(NAME shm_ring_ordered_duplex COMMAND shm_ring_tests --ordered-duplex)
        set_tests_properties(shm_ring_ordered_channel shm_ring_ordered_duplex PROPERTIES TIMEOUT 20)
    endif()
endif()

if(BUILD_BENCHMARKS)
    add_executable(shm_ring_bench_peer benchmarks/bench_peer.cpp)
    target_link_libraries(shm_ring_bench_peer PRIVATE shm_ring_lab)
endif()
