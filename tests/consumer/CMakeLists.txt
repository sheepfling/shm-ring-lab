cmake_minimum_required(VERSION 3.20)
project(shuttle_consumer LANGUAGES CXX)

find_package(Shuttle 0.0.1 CONFIG REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE Shuttle::shuttle)

enable_testing()
add_test(NAME installed_round_trip COMMAND consumer)
set_tests_properties(installed_round_trip PROPERTIES TIMEOUT 10)
