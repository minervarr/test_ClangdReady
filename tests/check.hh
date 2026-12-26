// SPDX-License-Identifier: AGPL-3.0-or-later
// Tiny assertion helpers shared by the test programs (no external framework).
#pragma once
#include <cstdio>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace crt {
inline int& failures() { static int n = 0; return n; }
inline std::vector<std::pair<std::string, std::function<void()>>>& registry() {
  static std::vector<std::pair<std::string, std::function<void()>>> r;
  return r;
}
struct Registrar {
  Registrar(const char* name, std::function<void()> fn) { registry().emplace_back(name, std::move(fn)); }
};
inline int run_all(int argc, char** argv) {
  std::string only = argc > 1 ? argv[1] : "";
  int ran = 0;
  for (auto& [name, fn] : registry()) {
    if (!only.empty() && name != only) continue;
    int before = failures();
    fn();
    ++ran;
    std::printf("%s %s\n", failures() == before ? "[ ok ]" : "[FAIL]", name.c_str());
  }
  std::printf("%d tests, %d failed checks\n", ran, failures());
  return failures() == 0 && ran > 0 ? 0 : 1;
}
}  // namespace crt

#define CR_TEST(name)                                         \
  static void name();                                         \
  static crt::Registrar registrar_##name(#name, name);        \
  static void name()
#define CHECK(cond)                                                                         \
  do {                                                                                      \
    if (!(cond)) {                                                                          \
      ++crt::failures();                                                                    \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);         \
    }                                                                                       \
  } while (0)
#define CHECK_EQ(a, b)                                                                      \
  do {                                                                                      \
    auto&& va_ = (a);                                                                       \
    auto&& vb_ = (b);                                                                       \
    if (!(va_ == vb_)) {                                                                    \
      ++crt::failures();                                                                    \
      std::fprintf(stderr, "%s:%d: CHECK_EQ failed: %s == %s\n", __FILE__, __LINE__, #a, #b); \
    }                                                                                       \
  } while (0)
