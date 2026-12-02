// SPDX-License-Identifier: Apache-2.0

/**
 * @file snapshot_errno.cpp
 * @brief Test program whose allocation crosses the first snapshot while
 * HEAPLINE_OUTPUT names a file that cannot be opened: the failed open must
 * not leak into errno, which free() in particular must keep.
 */

#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

int main() {
  constexpr std::size_t kSize = 32u << 20;
  errno                       = 0;
  void* ptr                   = std::malloc(kSize);
  if (!ptr) return 1;
  std::memset(ptr, 1, kSize);
  if (errno != 0) {
    std::fprintf(stderr, "malloc set errno to %d\n", errno);
    return 1;
  }
  errno = EINVAL;
  std::free(ptr);
  if (errno != EINVAL) {
    std::fprintf(stderr, "free changed errno to %d\n", errno);
    return 1;
  }
  return 0;
}
