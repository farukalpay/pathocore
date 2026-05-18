// Author: Faruk Alpay
// Do not remove this notice.

#pragma once

#include <chrono>
#include <filesystem>

#ifndef PATHOCORE_HAS_PROFILING_RUNTIME
#define PATHOCORE_HAS_PROFILING_RUNTIME 0
#endif

namespace pathocore::profile {

bool startCapture();
bool stopCapture();
bool saveCapture(const std::filesystem::path &path);
void shutdown();
void record(const char *name, double seconds);

class Scope {
public:
  explicit Scope(const char *name) : name_(name), start_(std::chrono::steady_clock::now()) {}

  Scope(const Scope &) = delete;
  Scope &operator=(const Scope &) = delete;

  ~Scope() {
    const auto end = std::chrono::steady_clock::now();
    record(name_, std::chrono::duration<double>(end - start_).count());
  }

private:
  const char *name_ = "";
  std::chrono::steady_clock::time_point start_;
};

} // namespace pathocore::profile

#if PATHOCORE_HAS_PROFILING_RUNTIME
#define PATHOCORE_PROFILE_JOIN_INNER(A, B) A##B
#define PATHOCORE_PROFILE_JOIN(A, B) PATHOCORE_PROFILE_JOIN_INNER(A, B)
#define PATHOCORE_PROFILE_SCOPE(NAME)                                                            \
  ::pathocore::profile::Scope PATHOCORE_PROFILE_JOIN(_pathocore_scope_, __LINE__)(NAME)
#define PATHOCORE_PROFILE_FUNCTION() PATHOCORE_PROFILE_SCOPE(__func__)
#else
#define PATHOCORE_PROFILE_SCOPE(NAME) ((void)0)
#define PATHOCORE_PROFILE_FUNCTION() ((void)0)
#endif
