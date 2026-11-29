// REVIEW ONLY: runtime-selected mutations for mutation testing (env REVIEW_MUT=<name>).
#pragma once
#include <cstdlib>
#include <cstring>
namespace review {
inline bool mut(char const* name) noexcept
{
  char const* const chosen = std::getenv("REVIEW_MUT");
  return chosen != nullptr && std::strcmp(chosen, name) == 0;
}
}  // namespace review
