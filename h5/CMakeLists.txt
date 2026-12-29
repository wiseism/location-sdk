cmake_minimum_required(VERSION 3.18)
project(location_sdk_wasm LANGUAGES C CXX)

if(NOT EMSCRIPTEN)
  message(STATUS "h5 WASM build requires Emscripten toolchain; skipping")
  return()
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(LOCATION_SDK_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LOCATION_SDK_BUILD_BENCHMARKS OFF CACHE BOOL "" FORCE)

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/../core location_sdk_core)

add_executable(location_sdk_wasm src/location_sdk_wasm.cpp)
set_target_properties(location_sdk_wasm PROPERTIES OUTPUT_NAME location_sdk)
target_link_libraries(location_sdk_wasm PRIVATE location_sdk::location_sdk)
target_link_options(location_sdk_wasm PRIVATE
  -lembind
  -sMODULARIZE=1
  -sEXPORT_NAME=createLocationSdkModule
  -sALLOW_MEMORY_GROWTH=1
  -sEXPORTED_RUNTIME_METHODS=['ccall','cwrap']
  -sENVIRONMENT=web,worker,node
)