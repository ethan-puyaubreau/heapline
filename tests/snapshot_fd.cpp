// SPDX-License-Identifier: Apache-2.0

/**
 * @file snapshot_fd.cpp
 * @brief Test program that closes the descriptor of its snapshot, as a daemon
 * closing all its descriptors would, and opens a file of its own that gets
 * the same number: later snapshots must not write into that file.
 * Usage: snapshot_fd FILE, with HEAPLINE_OUTPUT set to another file.
 */

#include <fcntl.h>
#include <unistd.h>

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

void* hold(std::size_t size) {
  void* ptr = std::malloc(size);
  if (ptr) std::memset(ptr, 1, size);
  return ptr;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) return 2;
  // 20 MiB crosses the first snapshot, which opens the record.
  void* first = hold(20u << 20);
  if (!first) return 1;
  // Find the descriptor of the record among those open.
  const char* record = std::getenv("HEAPLINE_OUTPUT");
  if (!record) return 2;
  int fd = -1;
  for (int n = 3; n < 1024 && fd < 0; ++n) {
    char link[64];
    char target[4096];
    std::snprintf(link, sizeof(link), "/proc/self/fd/%d", n);
    ssize_t len = readlink(link, target, sizeof(target) - 1);
    if (len < 0) continue;
    target[len] = '\0';
    if (std::strcmp(target, record) == 0) fd = n;
  }
  if (fd < 0) {
    std::fprintf(stderr, "no snapshot descriptor open\n");
    return 77;
  }
  close(fd);
  int mine = open(argv[1], O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
  if (mine != fd) {
    std::fprintf(stderr, "got descriptor %d, not %d\n", mine, fd);
    return 77;
  }
  static const char kText[] = "mine\n";
  if (write(mine, kText, sizeof(kText) - 1) != sizeof(kText) - 1) return 1;
  // 8 MiB more takes further snapshots.
  void* second = hold(8u << 20);
  if (!second) return 1;
  close(mine);
  char buf[64] = "";
  int in       = open(argv[1], O_RDONLY | O_CLOEXEC);
  ssize_t n    = in < 0 ? -1 : read(in, buf, sizeof(buf) - 1);
  if (in >= 0) close(in);
  if (n != sizeof(kText) - 1 || std::strcmp(buf, kText) != 0) {
    std::fprintf(stderr, "own file overwritten: '%s'\n", buf);
    return 1;
  }
  std::free(second);
  std::free(first);
  return 0;
}
