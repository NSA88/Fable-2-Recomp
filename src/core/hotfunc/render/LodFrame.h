#pragma once

#include <cstdlib>

namespace fable2::lod {

// A hook can replace a weak guest symbol at link time. Resolve addresses at
// runtime to keep the compiler from folding comparisons of distinct symbols.
template <class Function>
inline bool SameEntry(Function entry, Function original) {
  Function volatile resolved = entry;
  return resolved == original;
}

inline bool InlineFrame() {
#if defined(__clang__) && defined(_MSC_VER) && defined(_WIN32) && defined(__x86_64__) && \
    !defined(REXGLUE_PROFILE_GUEST_FUNCTIONS)
  static const bool enabled = [] {
    char off[2]{};
    size_t count = 0;
    const bool disabled = getenv_s(&count, off, sizeof(off), "FABLE_N8_NO_LOD") == 0 &&
                          count == sizeof(off) && off[0] == '1';
    return !disabled &&
           SameEntry(&__savegprlr_28, &__imp____savegprlr_28) &&
           SameEntry(&__restgprlr_28, &__imp____restgprlr_28);
  }();
#ifdef FABLE2_FUNC_TRACE_HOOKED
  if (fable2::functrace::g_flags.load(std::memory_order_relaxed) &
      fable2::functrace::detail::F_ENABLED) {
    return false;
  }
#endif
  return enabled;
#else
  return false;
#endif
}

}  // namespace fable2::lod
