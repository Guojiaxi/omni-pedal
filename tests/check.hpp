#pragma once

#include <cstdio>

inline int g_failures = 0;

struct TestCase {
  const char* name;
  void (*run)();
  TestCase* next;
  static inline TestCase* head = nullptr;
  TestCase(const char* n, void (*r)()) : name(n), run(r), next(head) { head = this; }
};

#define TEST(name)                                     \
  static void name();                                  \
  static const TestCase name##_case{#name, name};      \
  static void name()

#define CHECK(condition)                                                     \
  do {                                                                       \
    if (!(condition)) {                                                      \
      ++g_failures;                                                          \
      std::printf("%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
    }                                                                        \
  } while (false)
