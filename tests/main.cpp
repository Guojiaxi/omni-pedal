#include <cstdio>

#include "check.hpp"

int main() {
  int tests = 0;
  for (TestCase* t = TestCase::head; t; t = t->next, ++tests) {
    const int before = g_failures;
    t->run();
    if (g_failures != before) std::printf("FAILED %s\n", t->name);
  }
  std::printf("%d tests, %d failed checks\n", tests, g_failures);
  return g_failures == 0 ? 0 : 1;
}
