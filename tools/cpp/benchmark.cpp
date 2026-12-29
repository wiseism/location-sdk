#include <cstdio>

#include "location_sdk/version.hpp"

int main() {
  std::printf("{\"sdk_version\":\"%s\",\"status\":\"scaffold\"}\n", location_sdk::version_string());
  return 0;
}