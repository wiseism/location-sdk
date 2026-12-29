add_executable(location_benchmark
  benchmark.cpp
)
target_link_libraries(location_benchmark PRIVATE location_sdk::location_sdk)
target_compile_features(location_benchmark PRIVATE cxx_std_17)
if(NOT MSVC)
  target_compile_options(location_benchmark PRIVATE -Wall -Wextra -Wpedantic -O2)
endif()