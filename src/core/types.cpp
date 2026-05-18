#include "pathocore/core/types.hpp"

#include <sstream>

namespace pathocore {

Version version() {
  return {.major = 0, .minor = 1, .patch = 0};
}

std::string versionString() {
  const Version v = version();
  std::ostringstream out;
  out << v.major << '.' << v.minor << '.' << v.patch;
  if (!v.suffix.empty()) {
    out << '-' << v.suffix;
  }
  return out.str();
}

} // namespace pathocore
