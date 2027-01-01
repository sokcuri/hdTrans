#pragma once
// The switches of an experiment build (CMake HDTRANS_PASS_EXPERIMENTS, docs/testing.md).
#include <string_view>

namespace hdTrans::word {

// Whether HDTRANS_PASS_SKIP names the sentence pass or the condition of a join name (flush.cpp); never in another build.
#ifdef HDTRANS_PASS_EXPERIMENTS
bool Skipped(std::string_view name);
#else
constexpr bool Skipped(std::string_view) { return false; }
#endif

}  // namespace hdTrans::word
