add_executable(location_benchmark
  benchmark.cpp
)
target_link_libraries(location_benchmark PRIVATE location_sdk::location_sdk)
target_compile_features(location_benchmark PRIVATE cxx_std_17)
if(NOT MSVC)
  target_compile_options(location_benchmark PRIVATE -Wall -Wextra -Wpedantic -O2)
endif()

add_executable(attendance_cli
  attendance_cli.cpp
)
target_link_libraries(attendance_cli PRIVATE location_sdk::location_sdk)
target_compile_features(attendance_cli PRIVATE cxx_std_17)
if(NOT MSVC)
  target_compile_options(attendance_cli PRIVATE -Wall -Wextra -Wpedantic -O2)
endif()

add_executable(location_c_api_consumer
  c_api_consumer.c
)
set_target_properties(location_c_api_consumer PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON LINKER_LANGUAGE CXX)
target_link_libraries(location_c_api_consumer PRIVATE location_sdk::location_sdk)
if(NOT MSVC)
  target_compile_options(location_c_api_consumer PRIVATE -Wall -Wextra -Wpedantic)
endif()