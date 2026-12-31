#pragma once
// SHA-256 digests, in hexadecimal, of what a compiled dictionary depends on; the build writes them (CMakeLists.txt).
#include <string_view>

namespace hdTrans::dict::internal {

extern const std::string_view kDataId;      // the sources and the rules of src/core
extern const std::string_view kBuiltinId;   // the builtin tables
extern const std::string_view kCompilerId;  // the compiler and its flags

}  // namespace hdTrans::dict::internal
