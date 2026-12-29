cmake_minimum_required(VERSION 3.18)
project(location_sdk_jni LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(LOCATION_SDK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LOCATION_SDK_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../../../../core location_sdk_core)

add_library(location_sdk_jni SHARED attendance_jni.cpp)
target_include_directories(location_sdk_jni PRIVATE ${CMAKE_CURRENT_LIST_DIR}/../../../../core/include)
target_link_libraries(location_sdk_jni PRIVATE location_sdk::location_sdk log)
target_link_options(location_sdk_jni PRIVATE "-Wl,-z,max-page-size=16384")