cmake_minimum_required(VERSION 3.18)
project(location_sdk_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(LOCATION_SDK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LOCATION_SDK_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)

# Reuse the single C++ core implementation.
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../../core location_sdk_core)

add_library(location_sdk_jni SHARED location_sdk_jni.cpp)
target_link_libraries(location_sdk_jni PRIVATE location_sdk::location_sdk log)