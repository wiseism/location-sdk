#include "location_sdk/version.hpp"

#include "test_framework.hpp"

TEST_CASE(version_is_non_empty) {
  CHECK(location_sdk::version_string() != nullptr);
  CHECK_GT(location_sdk::version_string()[0], '\0');
}