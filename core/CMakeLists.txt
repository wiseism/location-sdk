file(GLOB LOCATION_SDK_SOURCES CONFIGURE_DEPENDS
  "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
)

add_library(location_sdk STATIC ${LOCATION_SDK_SOURCES})
add_library(location_sdk::location_sdk ALIAS location_sdk)

target_include_directories(location_sdk
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_features(location_sdk PUBLIC cxx_std_17)

if(MSVC)
  target_compile_options(location_sdk PRIVATE /W4 /WX)
else()
  target_compile_options(location_sdk PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion)
endif()

if(LOCATION_SDK_ENABLE_SANITIZERS AND NOT MSVC)
  target_compile_options(location_sdk PUBLIC -fsanitize=address,undefined -fno-omit-frame-pointer)
  target_link_options(location_sdk PUBLIC -fsanitize=address,undefined)
endif()

if(LOCATION_SDK_BUILD_TESTS)
  enable_testing()
  file(GLOB LOCATION_SDK_TEST_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp"
  )
  add_executable(location_sdk_tests ${LOCATION_SDK_TEST_SOURCES})
  target_link_libraries(location_sdk_tests PRIVATE location_sdk)
  target_include_directories(location_sdk_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/tests")
  if(MSVC)
    target_compile_options(location_sdk_tests PRIVATE /W4)
  else()
    target_compile_options(location_sdk_tests PRIVATE -Wall -Wextra -Wpedantic)
  endif()
  add_test(NAME location_sdk_tests COMMAND location_sdk_tests)
endif()