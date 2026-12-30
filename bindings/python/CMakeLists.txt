cmake_minimum_required(VERSION 3.26)
project(shuttle_python LANGUAGES CXX)

find_package(Python 3.12 REQUIRED COMPONENTS Interpreter Development.Module Development.SABIModule)
find_package(nanobind CONFIG REQUIRED)

# Use the same transport sources as the standalone package. Keep the native
# library private to the extension, with no runtime DLL or Python dependencies.
set(BUILD_SHARED_LIBS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_subdirectory(../.. core)
nanobind_add_module(_native STABLE_ABI NB_STATIC module.cpp)
target_link_libraries(_native PRIVATE Shuttle::shuttle)
install(TARGETS _native LIBRARY DESTINATION shuttle_ipc RUNTIME DESTINATION shuttle_ipc)
