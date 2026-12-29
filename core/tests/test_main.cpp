#include <exception>
#include <iostream>

#include "test_framework.hpp"

int main() {
  int passed = 0;
  int failed = 0;
  for (const auto& test : ls_test::registry()) {
    try {
      test.fn();
      ++passed;
      std::cout << "[ PASS ] " << test.name << "\n";
    } catch (const ls_test::TestFailure& f) {
      ++failed;
      std::cout << "[ FAIL ] " << test.name << "\n         " << f.message << "\n";
    } catch (const std::exception& e) {
      ++failed;
      std::cout << "[ FAIL ] " << test.name << " (exception: " << e.what() << ")\n";
    } catch (...) {
      ++failed;
      std::cout << "[ FAIL ] " << test.name << " (unknown exception)\n";
    }
  }
  std::cout << "\n" << passed << " passed, " << failed << " failed\n";
  return failed == 0 ? 0 : 1;
}