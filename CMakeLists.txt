cmake_minimum_required(VERSION 3.16)
project(location_sdk VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(LOCATION_SDK_BUILD_TESTS "Build unit tests" ON)
option(LOCATION_SDK_BUILD_BENCHMARKS "Build benchmark binaries" ON)
set(BUILD_TESTING ${LOCATION_SDK_BUILD_TESTS} CACHE BOOL "Build tests" FORCE)
option(LOCATION_SDK_ENABLE_SANITIZERS "Enable ASan/UBSan when supported" OFF)

include(CTest)
if(BUILD_TESTING)
  enable_testing()
endif()

add_subdirectory(core)

if(LOCATION_SDK_BUILD_BENCHMARKS)
  add_subdirectory(tools/cpp)
endif()